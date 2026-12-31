package EhciStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/usb/generic/ehci. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative USB 2.0 host controller specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item EhciSpec10 : NormativeSpecification {
        doc /* Enhanced Host Controller Interface (EHCI) Specification Revision 1.0. */
        :>> identifier = "Enhanced Host Controller Interface Specification";
        :>> title = "Enhanced Host Controller Interface Specification for Universal Serial Bus";
        :>> version = "Rev. 1.0";
        :>> uri = "https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/ehci-specification-for-usb.pdf";
    }
}

package EhciTypes {
    doc /* Lifecycle and safety profile types for the generic USB EHCI driver. */
    private import ScalarValues::*;

    enum def ControllerState {
        doc /* Lifecycle states for one USB EHCI controller instance. */
        enum uninitialized;
        enum handoff;
        enum resetting;
        enum ready;
        enum error;
    }

    attribute def EhciProfile {
        doc /* Runtime safety flags governing PCI identity, BAR decoding, DMA, and isolation. */
        attribute lifecycle_state : ControllerState;
        attribute class_supported : Boolean;
        attribute bar_valid : Boolean;
        attribute dma_bounded : Boolean;
        attribute portsc_safe : Boolean;
        attribute cap_confined : Boolean;
    }
}

package EhciRequirements {
    doc /* Scoped requirements governing userspace/drivers/usb/generic/ehci. */
    private import EhciTypes::*;
    private import EhciStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-EHCI-001'> EhciDiscoveryReq {
        doc /* The driver shall validate EHCI class identity, 1 kB BAR0 alignment, and command masking. */
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        subject profile : EhciProfile;
        require constraint {
            profile.class_supported and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-EHCI-001-01'> EhciIdConstantsLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        doc /* The types header shall declare EHCI PCI class codes and aperture sizes. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-001-02'> EhciPciOffsetsLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and command masks. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-001-03'> EhciDeviceInfoLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        doc /* The types header shall define a fixed-size record holding discovered EHCI coordinates. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-001-04'> EhciDiscoveryImplLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        doc /* The types implementation shall validate class codes and decode BAR0 addresses. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002'> EhciDmaAndPortSafetyReq {
        doc /* The driver shall enforce DMA alignment, EECP bounds, and safe PORTSC writes. */
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.3 / 3.5";
            normType = "shall";
        }
        subject profile : EhciProfile;
        require constraint {
            profile.dma_bounded and profile.portsc_safe
        }
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-01'> EhciRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.2 / 2.3";
            normType = "shall";
        }
        doc /* The types header shall declare capability and operational register offsets. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-02'> EhciBitmasksLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.3";
            normType = "shall";
        }
        doc /* The types header shall declare USBCMD, USBSTS, HCCPARAMS, and PORTSC bitmasks. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-03'> EhciQueueStructsLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 3.5 / 3.6";
            normType = "shall";
        }
        doc /* The types header shall define packed 32-byte qTD and 48-byte QH structures. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-04'> EhciStatusEnumLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 4.1";
            normType = "shall";
        }
        doc /* The types header shall enumerate typed outcome codes for EHCI operations. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-05'> EhciValidatorsImplLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.3.9 / 5.1";
            normType = "shall";
        }
        doc /* The types implementation shall sanitise PORTSC writes and validate DMA layouts. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-06'> EhciSchedRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.3";
            normType = "shall";
        }
        doc /* The types header shall declare schedule, config flag, and port register offsets. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-07'> EhciHandoffConstantsLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.3 / 5.1";
            normType = "shall";
        }
        doc /* The types header shall declare legacy handoff, PORTSC, and QTD constants. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-08'> EhciEndpointAndQtdBufLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 3.5 / 3.6 / Appendix B";
            normType = "shall";
        }
        doc /* The types header shall declare IAA bits, page limits, and endpoint config types. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-002-09'> EhciQtdBufEncodeLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 3.5 / 3.6 / Appendix B";
            normType = "shall";
        }
        doc /* The types module shall validate endpoints and build five-page qTD buffer lists. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-003'> EhciDriverOpsReq {
        doc /* The driver shall perform bounded handoff, reset, async transfers, and port routing. */
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 4.1 / 4.10";
            normType = "shall";
        }
        subject profile : EhciProfile;
        require constraint {
            profile.bar_valid and profile.dma_bounded and profile.portsc_safe
        }
    }

    requirement def <'VICTORIOS-DRV-EHCI-003-01'> EhciProbeLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        doc /* The driver header shall probe dual EHCI controllers and mask PCI status bits. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-003-02'> EhciInitLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 4.1";
            normType = "shall";
        }
        doc /* The driver header shall halt, reset, and configure periodic and async schedules. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-003-03'> EhciTransfersLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 4.10";
            normType = "shall";
        }
        doc /* The driver header shall execute bounded qTD transfers and safe port resets. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-003-04'> EhciPrivateHelpersLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 5.1";
            normType = "shall";
        }
        doc /* The driver header shall isolate halt, handoff, routing, and IRQ helpers. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-003-05'> EhciAsyncQuiesceLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 4.8.2";
            normType = "shall";
        }
        doc /* The driver header shall quiesce async qTDs via IAA before DMA reuse. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-004'> EhciRing3IsoReq {
        doc /* The Ring-3 adapter shall map EHCI MMIO and DMA solely via kernel capabilities. */
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        subject profile : EhciProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-EHCI-004-01'> EhciCapSlotsLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall declare fixed capability slots for EHCI frames. */
    }

    requirement def <'VICTORIOS-DRV-EHCI-004-02'> EhciMapAdapterLeaf {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification";
            volume = "Rev. 1.0";
            clause = "Sec. 2.1";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall map device frames and query physical DMA addresses safely. */
    }

    dependency ehci_001_std from EhciDiscoveryReq to EhciSpec10;
    dependency ehci_002_std from EhciDmaAndPortSafetyReq to EhciSpec10;
    dependency ehci_003_std from EhciDriverOpsReq to EhciSpec10;
    dependency ehci_004_std from EhciRing3IsoReq to EhciSpec10;
}

package EhciBlocks {
    doc /* Structural contract for the freestanding generic USB EHCI driver. */
    private import EhciTypes::*;
    private import EhciRequirements::*;

    part def EhciController {
        doc /* Freestanding Ring-3 USB 2.0 EHCI host controller driver. */
        attribute profile : EhciProfile;
        assert satisfy requirement req001 : EhciDiscoveryReq by profile;
        assert satisfy requirement req002 : EhciDmaAndPortSafetyReq by profile;
        assert satisfy requirement req003 : EhciDriverOpsReq by profile;
        assert satisfy requirement req004 : EhciRing3IsoReq by profile;
    }
}

package EhciVerification {
    doc /* Verification trace records for userspace/drivers/usb/generic/ehci requirements. */
    private import EhciRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyEhci001 {
        doc /* Parent trace for VICTORIOS-DRV-EHCI-001 discovery requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-001";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp, userspace/drivers/usb/generic/ehci/src/EhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciDiscoveryReq;
        }
    }

    verification def VerifyEhci002 {
        doc /* Parent trace for VICTORIOS-DRV-EHCI-002 DMA and port requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp, userspace/drivers/usb/generic/ehci/src/EhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciDmaAndPortSafetyReq;
        }
    }

    verification def VerifyEhci003 {
        doc /* Parent trace for VICTORIOS-DRV-EHCI-003 driver operations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-003";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciDriverOpsReq;
        }
    }

    verification def VerifyEhci004 {
        doc /* Parent trace auditing Ring-3 capability-confined EHCI mapping. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-004";
            subsystem = "ehci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciRing3IsoReq;
        }
    }

    verification def TraceEhci00101 {
        doc /* Traces VICTORIOS-DRV-EHCI-001-01 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-001-01";
            parentRequirementId = "VICTORIOS-DRV-EHCI-001";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciIdConstantsLeaf;
        }
    }

    verification def TraceEhci00102 {
        doc /* Traces VICTORIOS-DRV-EHCI-001-02 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-001-02";
            parentRequirementId = "VICTORIOS-DRV-EHCI-001";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciPciOffsetsLeaf;
        }
    }

    verification def TraceEhci00103 {
        doc /* Traces VICTORIOS-DRV-EHCI-001-03 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-001-03";
            parentRequirementId = "VICTORIOS-DRV-EHCI-001";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciDeviceInfoLeaf;
        }
    }

    verification def TraceEhci00104 {
        doc /* Traces VICTORIOS-DRV-EHCI-001-04 to EhciTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-001-04";
            parentRequirementId = "VICTORIOS-DRV-EHCI-001";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/src/EhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciDiscoveryImplLeaf;
        }
    }

    verification def TraceEhci00201 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-01 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-01";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciRegOffsetsLeaf;
        }
    }

    verification def TraceEhci00202 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-02 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-02";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciBitmasksLeaf;
        }
    }

    verification def TraceEhci00203 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-03 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-03";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciQueueStructsLeaf;
        }
    }

    verification def TraceEhci00204 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-04 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-04";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciStatusEnumLeaf;
        }
    }

    verification def TraceEhci00205 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-05 to EhciTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-05";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/src/EhciTypes.cpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciValidatorsImplLeaf;
        }
    }

    verification def TraceEhci00206 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-06 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-06";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciSchedRegOffsetsLeaf;
        }
    }

    verification def TraceEhci00207 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-07 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-07";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciHandoffConstantsLeaf;
        }
    }

    verification def TraceEhci00301 {
        doc /* Traces VICTORIOS-DRV-EHCI-003-01 to EhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-003-01";
            parentRequirementId = "VICTORIOS-DRV-EHCI-003";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciProbeLeaf;
        }
    }

    verification def TraceEhci00302 {
        doc /* Traces VICTORIOS-DRV-EHCI-003-02 to EhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-003-02";
            parentRequirementId = "VICTORIOS-DRV-EHCI-003";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciInitLeaf;
        }
    }

    verification def TraceEhci00303 {
        doc /* Traces VICTORIOS-DRV-EHCI-003-03 to EhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-003-03";
            parentRequirementId = "VICTORIOS-DRV-EHCI-003";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciTransfersLeaf;
        }
    }

    verification def TraceEhci00304 {
        doc /* Traces VICTORIOS-DRV-EHCI-003-04 to EhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-003-04";
            parentRequirementId = "VICTORIOS-DRV-EHCI-003";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciPrivateHelpersLeaf;
        }
    }

    verification def TraceEhci00401 {
        doc /* Traces VICTORIOS-DRV-EHCI-004-01 to EhciRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-004-01";
            parentRequirementId = "VICTORIOS-DRV-EHCI-004";
            subsystem = "ehci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciCapSlotsLeaf;
        }
    }

    verification def TraceEhci00402 {
        doc /* Traces VICTORIOS-DRV-EHCI-004-02 to EhciRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-004-02";
            parentRequirementId = "VICTORIOS-DRV-EHCI-004";
            subsystem = "ehci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciMapAdapterLeaf;
        }
    }

    verification def TraceEhci00208 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-08 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-08";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciEndpointAndQtdBufLeaf;
        }
    }

    verification def TraceEhci00209 {
        doc /* Traces VICTORIOS-DRV-EHCI-002-09 to EhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-002-09";
            parentRequirementId = "VICTORIOS-DRV-EHCI-002";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciTypes.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciQtdBufEncodeLeaf;
        }
    }

    verification def TraceEhci00305 {
        doc /* Traces VICTORIOS-DRV-EHCI-003-05 to EhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-EHCI-003-05";
            parentRequirementId = "VICTORIOS-DRV-EHCI-003";
            subsystem = "ehci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciDriver.hpp";
            smtProof = "userspace/drivers/usb/generic/ehci/verification/smt/ehci_proof.py";
            bmcProof = "userspace/drivers/usb/generic/ehci/verification/bmc/ehci_bmc.cpp";
            tlaModel = "userspace/drivers/usb/generic/ehci/verification/tla/Ehci.tla";
            runtimeTest = "userspace/drivers/usb/generic/ehci/tests/EhciTest.cpp";
        }
        objective {
            verify requirement req : EhciAsyncQuiesceLeaf;
        }
    }
}
