package XhciStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/usb/generic/xhci. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative USB host controller specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item XhciSpec12 : NormativeSpecification {
        doc /* eXtensible Host Controller Interface (xHCI) Revision 1.2 specification. */
        :>> identifier = "eXtensible Host Controller Interface Specification";
        :>> title = "eXtensible Host Controller Interface for Universal Serial Bus";
        :>> version = "Rev. 1.2";
        :>> uri = "https://www.intel.com/content/www/us/en/products/docs/io/universal-serial-bus/extensible-host-controler-interface-usb-xhci.html";
    }
}

package XhciTypes {
    doc /* Lifecycle and safety profile types for the generic USB xHCI driver. */
    private import ScalarValues::*;

    enum def ControllerState {
        doc /* Lifecycle states for one USB xHCI controller instance. */
        enum uninitialized;
        enum handoff;
        enum resetting;
        enum ready;
        enum error;
    }

    attribute def XhciProfile {
        doc /* Runtime safety flags governing PCI identity, BAR decoding, rings, and isolation. */
        attribute lifecycle_state : ControllerState;
        attribute class_supported : Boolean;
        attribute bar_valid : Boolean;
        attribute dma_bounded : Boolean;
        attribute portsc_safe : Boolean;
        attribute cap_confined : Boolean;
    }
}

package XhciRequirements {
    doc /* Scoped requirements governing userspace/drivers/usb/generic/xhci. */
    private import XhciTypes::*;
    private import XhciStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-XHCI-001'> XhciDiscoveryReq {
        doc /* The driver shall validate xHCI class identity, 64-bit BAR0 alignment, and command masking. */
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        subject profile : XhciProfile;
        require constraint {
            profile.class_supported and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-XHCI-001-01'> XhciIdConstantsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        doc /* The types header shall declare xHCI PCI class codes, vendor offsets, and aperture sizes. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-001-02'> XhciPciOffsetsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and Intel routing registers. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-001-03'> XhciDeviceInfoLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        doc /* The types header shall define a fixed-size record holding discovered xHCI coordinates. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-001-04'> XhciDiscoveryImplLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        doc /* The types implementation shall validate class codes and decode 64-bit BAR0 addresses. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002'> XhciRingsAndPortSafetyReq {
        doc /* The driver shall enforce DMA alignment, ring bounds, and safe PORTSC writes. */
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.4 / 6.4";
            normType = "shall";
        }
        subject profile : XhciProfile;
        require constraint {
            profile.dma_bounded and profile.portsc_safe
        }
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-01'> XhciRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.3 / 5.4";
            normType = "shall";
        }
        doc /* The types header shall declare capability, operational, runtime, and port register offsets. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-02'> XhciBitmasksLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.4";
            normType = "shall";
        }
        doc /* The types header shall declare USBCMD, USBSTS, PORTSC, and TRB control flags. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-03'> XhciTrbStructsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 6.4 / 6.5";
            normType = "shall";
        }
        doc /* The types header shall define packed 16-byte TRB and ERST entry structures. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-04'> XhciStatusEnumLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.2";
            normType = "shall";
        }
        doc /* The types header shall enumerate typed outcome codes for xHCI operations. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-05'> XhciValidatorsImplLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.4.8 / 6.1";
            normType = "shall";
        }
        doc /* The types implementation shall sanitise PORTSC writes and validate DMA layouts. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-06'> XhciRtRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.5";
            normType = "shall";
        }
        doc /* The types header shall declare operational port and runtime interrupter offsets. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-07'> XhciRingConstantsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 6.4";
            normType = "shall";
        }
        doc /* The types header shall declare PORTSC masks, link TRB, and ring sizing constants. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-08'> XhciScratchpadAndFlowLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.20 / 4.9.3";
            normType = "shall";
        }
        doc /* The types module shall decode HCSPARAMS2 scratchpads and validate pool bounds. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-002-09'> XhciMmioOffsetBoundsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.3";
            normType = "shall";
        }
        doc /* The types module shall bound CAPLENGTH, RTSOFF, DBOFF, and DCBAA slot limits. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-003'> XhciDriverOpsReq {
        doc /* The driver shall execute bounded BIOS handoff, reset, ring enqueue, and event polling. */
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.2 / 4.9";
            normType = "shall";
        }
        subject profile : XhciProfile;
        require constraint {
            profile.bar_valid and profile.dma_bounded and profile.portsc_safe
        }
    }

    requirement def <'VICTORIOS-DRV-XHCI-003-01'> XhciProbeLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        doc /* The driver header shall probe xHCI controllers and mask PCI status bits cleanly. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-003-02'> XhciInitLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.2";
            normType = "shall";
        }
        doc /* The driver header shall halt, reset, and configure DCBAA, command, and event rings. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-003-03'> XhciRingsAndPortsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.9";
            normType = "shall";
        }
        doc /* The driver header shall enqueue command TRBs, poll events, and reset root ports safely. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-003-04'> XhciPrivateHelpersLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.22.1";
            normType = "shall";
        }
        doc /* The driver header shall isolate private handoff, halt, zeroing, and IRQ helpers. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-003-05'> XhciFlowAndShutdownLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.9.3 / 4.20";
            normType = "shall";
        }
        doc /* The driver header shall bound in-flight commands and release scratchpads on shutdown. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-004'> XhciRing3IsoReq {
        doc /* The Ring-3 adapter shall map xHCI MMIO and DMA solely via kernel capabilities. */
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        subject profile : XhciProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-XHCI-004-01'> XhciCapSlotsLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall declare fixed capability slots for xHCI frames. */
    }

    requirement def <'VICTORIOS-DRV-XHCI-004-02'> XhciMapAdapterLeaf {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 5.2";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall map device frames and query physical DMA addresses safely. */
    }

    dependency xhci_001_std from XhciDiscoveryReq to XhciSpec12;
    dependency xhci_002_std from XhciRingsAndPortSafetyReq to XhciSpec12;
    dependency xhci_003_std from XhciDriverOpsReq to XhciSpec12;
    dependency xhci_004_std from XhciRing3IsoReq to XhciSpec12;
}

package XhciBlocks {
    doc /* Structural contract for the freestanding generic USB xHCI driver. */
    private import XhciTypes::*;
    private import XhciRequirements::*;

    part def XhciController {
        doc /* Freestanding Ring-3 USB 3.0 xHCI host controller driver. */
        attribute profile : XhciProfile;
        assert satisfy requirement req001 : XhciDiscoveryReq by profile;
        assert satisfy requirement req002 : XhciRingsAndPortSafetyReq by profile;
        assert satisfy requirement req003 : XhciDriverOpsReq by profile;
        assert satisfy requirement req004 : XhciRing3IsoReq by profile;
    }
}

package XhciVerification {
    doc /* Verification trace records for userspace/drivers/usb/generic/xhci requirements. */
    private import XhciRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyXhci001 {
        doc /* Parent trace for VICTORIOS-DRV-XHCI-001 discovery requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-001";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp, userspace/drivers/usb/generic/xhci/src/XhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciDiscoveryReq;
        }
    }

    verification def VerifyXhci002 {
        doc /* Parent trace for VICTORIOS-DRV-XHCI-002 ring and port requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp, userspace/drivers/usb/generic/xhci/src/XhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciRingsAndPortSafetyReq;
        }
    }

    verification def VerifyXhci003 {
        doc /* Parent trace for VICTORIOS-DRV-XHCI-003 driver operations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-003";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciDriverOpsReq;
        }
    }

    verification def VerifyXhci004 {
        doc /* Parent trace auditing Ring-3 capability-confined xHCI mapping. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-004";
            subsystem = "xhci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciRing3IsoReq;
        }
    }

    verification def TraceXhci00101 {
        doc /* Traces VICTORIOS-DRV-XHCI-001-01 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-001-01";
            parentRequirementId = "VICTORIOS-DRV-XHCI-001";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciIdConstantsLeaf;
        }
    }

    verification def TraceXhci00102 {
        doc /* Traces VICTORIOS-DRV-XHCI-001-02 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-001-02";
            parentRequirementId = "VICTORIOS-DRV-XHCI-001";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciPciOffsetsLeaf;
        }
    }

    verification def TraceXhci00103 {
        doc /* Traces VICTORIOS-DRV-XHCI-001-03 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-001-03";
            parentRequirementId = "VICTORIOS-DRV-XHCI-001";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciDeviceInfoLeaf;
        }
    }

    verification def TraceXhci00104 {
        doc /* Traces VICTORIOS-DRV-XHCI-001-04 to XhciTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-001-04";
            parentRequirementId = "VICTORIOS-DRV-XHCI-001";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/src/XhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciDiscoveryImplLeaf;
        }
    }

    verification def TraceXhci00201 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-01 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-01";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciRegOffsetsLeaf;
        }
    }

    verification def TraceXhci00202 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-02 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-02";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciBitmasksLeaf;
        }
    }

    verification def TraceXhci00203 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-03 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-03";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciTrbStructsLeaf;
        }
    }

    verification def TraceXhci00204 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-04 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-04";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciStatusEnumLeaf;
        }
    }

    verification def TraceXhci00205 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-05 to XhciTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-05";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/src/XhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciValidatorsImplLeaf;
        }
    }

    verification def TraceXhci00206 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-06 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-06";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciRtRegOffsetsLeaf;
        }
    }

    verification def TraceXhci00207 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-07 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-07";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciRingConstantsLeaf;
        }
    }

    verification def TraceXhci00301 {
        doc /* Traces VICTORIOS-DRV-XHCI-003-01 to XhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-003-01";
            parentRequirementId = "VICTORIOS-DRV-XHCI-003";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciProbeLeaf;
        }
    }

    verification def TraceXhci00302 {
        doc /* Traces VICTORIOS-DRV-XHCI-003-02 to XhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-003-02";
            parentRequirementId = "VICTORIOS-DRV-XHCI-003";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciInitLeaf;
        }
    }

    verification def TraceXhci00303 {
        doc /* Traces VICTORIOS-DRV-XHCI-003-03 to XhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-003-03";
            parentRequirementId = "VICTORIOS-DRV-XHCI-003";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciRingsAndPortsLeaf;
        }
    }

    verification def TraceXhci00304 {
        doc /* Traces VICTORIOS-DRV-XHCI-003-04 to XhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-003-04";
            parentRequirementId = "VICTORIOS-DRV-XHCI-003";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciPrivateHelpersLeaf;
        }
    }

    verification def TraceXhci00401 {
        doc /* Traces VICTORIOS-DRV-XHCI-004-01 to XhciRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-004-01";
            parentRequirementId = "VICTORIOS-DRV-XHCI-004";
            subsystem = "xhci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciCapSlotsLeaf;
        }
    }

    verification def TraceXhci00402 {
        doc /* Traces VICTORIOS-DRV-XHCI-004-02 to XhciRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-004-02";
            parentRequirementId = "VICTORIOS-DRV-XHCI-004";
            subsystem = "xhci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciMapAdapterLeaf;
        }
    }

    verification def TraceXhci00208 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-08 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-08";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciScratchpadAndFlowLeaf;
        }
    }

    verification def TraceXhci00209 {
        doc /* Traces VICTORIOS-DRV-XHCI-002-09 to XhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-002-09";
            parentRequirementId = "VICTORIOS-DRV-XHCI-002";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciMmioOffsetBoundsLeaf;
        }
    }

    verification def TraceXhci00305 {
        doc /* Traces VICTORIOS-DRV-XHCI-003-05 to XhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XHCI-003-05";
            parentRequirementId = "VICTORIOS-DRV-XHCI-003";
            subsystem = "xhci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/xhci/verification/smt/xhci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/xhci/verification/bmc/xhci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/xhci/verification/tla/Xhci.tla";
            runtimeTest = "userspace/drivers/usb/generic/xhci/tests/XhciTest.cpp";
        }
        objective {
            verify requirement req : XhciFlowAndShutdownLeaf;
        }
    }
}
