package C610AhciStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/storage/intel/c610_ahci. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative storage controller specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item AhciSpec131 : NormativeSpecification {
        doc /* Serial ATA AHCI 1.3.1 specification defining HBA registers, DMA, and BIOS handoff. */
        :>> identifier = "Serial ATA AHCI 1.3.1";
        :>> title = "Serial ATA Advanced Host Controller Interface Specification";
        :>> version = "1.3.1";
        :>> uri = "https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf";
    }

    item IntelC610PchDatasheet : NormativeSpecification {
        doc /* Intel C610/X99 PCH datasheet defining sSATA ABAR sizing and PCI identifiers. */
        :>> identifier = "Intel C610/X99 PCH Datasheet";
        :>> title = "Intel C610 Series Chipset and X99 Chipset Platform Controller Hub Datasheet";
        :>> version = "Volume 1";
        :>> uri = "https://www.intel.com/content/www/us/en/products/docs/chipsets/c610-x99-chipset-datasheet.html";
    }
}

package C610AhciTypes {
    doc /* Lifecycle and safety profile types for the Intel C610/X99 AHCI driver. */
    private import ScalarValues::*;

    enum def ControllerState {
        doc /* Lifecycle states for one Intel C610/X99 AHCI controller instance. */
        enum uninitialized;
        enum handoff;
        enum ready;
        enum error;
    }

    attribute def C610AhciProfile {
        doc /* Runtime safety flags governing PCI identity, aperture bounds, DMA, and isolation. */
        attribute lifecycle_state : ControllerState;
        attribute id_supported : Boolean;
        attribute abar_valid : Boolean;
        attribute dma_bounded : Boolean;
        attribute handoff_bounded : Boolean;
        attribute cap_confined : Boolean;
    }
}

package C610AhciRequirements {
    doc /* Scoped requirements governing userspace/drivers/storage/intel/c610_ahci. */
    private import C610AhciTypes::*;
    private import C610AhciStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-C610AHCI-001'> C610AhciDiscoveryReq {
        doc /* The driver shall validate Intel AHCI identity, ABAR alignment, and aperture port limits. */
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "SATA and sSATA PCI Registers";
            normType = "shall";
        }
        subject profile : C610AhciProfile;
        require constraint {
            profile.id_supported and profile.abar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-001-01'> C610AhciIdConstantsLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "DID, VID, and ABAR Size";
            normType = "shall";
        }
        doc /* The types header shall declare supported Intel AHCI identifiers and aperture sizing constants. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-001-02'> C610AhciPciOffsetsLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 2";
            clause = "PCI Configuration Registers";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and command masks. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-001-03'> C610AhciDeviceInfoLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 2";
            clause = "HBA Metadata";
            normType = "shall";
        }
        doc /* The types header shall define a fixed-size record holding discovered AHCI metadata. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-001-04'> C610AhciDiscoveryImplLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 2.1";
            clause = "ABAR Decoding and Command Masking";
            normType = "shall";
        }
        doc /* The types implementation shall validate IDs, ABAR alignment, aperture limits, and R/W1C masking. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-002'> C610AhciBoundsAndHandoffReq {
        doc /* The driver shall enforce DMA addressing limits, port offsets, and BIOS handoff rules. */
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 3";
            clause = "Generic Host Control and Handoff";
            normType = "shall";
        }
        subject profile : C610AhciProfile;
        require constraint {
            profile.dma_bounded and profile.handoff_bounded
        }
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-002-01'> C610AhciHbaOffsetsLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 3.1";
            clause = "HBA Register Map";
            normType = "shall";
        }
        doc /* The types header shall declare HBA register offsets including CAP2 and BOHC. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-002-02'> C610AhciBitmasksLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 3.1";
            clause = "CAP, CAP2, GHC, and BOHC Flags";
            normType = "shall";
        }
        doc /* The types header shall declare bitmasks for S64A, BOH, BOHC, and GHC flags. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-002-03'> C610AhciPortGeomLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 3.3";
            clause = "Port Register Bank Geometry";
            normType = "shall";
        }
        doc /* The types header shall declare port bank geometry and bounded polling constants. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-002-04'> C610AhciStatusEnumLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 10";
            clause = "Error Reporting";
            normType = "shall";
        }
        doc /* The types header shall enumerate typed outcome codes for controller operations. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-002-05'> C610AhciBoundsImplLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 3.1 / 10.6";
            clause = "DMA Bounds, Port Bounds, and Handoff";
            normType = "shall";
        }
        doc /* The types implementation shall validate DMA ranges, port offsets, and handoff completion. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-003'> C610AhciDriverOpsReq {
        doc /* The driver shall perform bounded handoff, rollback zeroization, and safe sector I/O. */
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 10";
            clause = "Software Initialization and Operation";
            normType = "shall";
        }
        subject profile : C610AhciProfile;
        require constraint {
            profile.dma_bounded and profile.handoff_bounded and profile.abar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-003-01'> C610AhciProbeLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 2";
            clause = "Controller Discovery";
            normType = "shall";
        }
        doc /* The driver header shall probe PCI coordinates safely and enable command bits cleanly. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-003-02'> C610AhciInitLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 10.1";
            clause = "Initialization Sequence";
            normType = "shall";
        }
        doc /* The driver header shall initialise ports with handoff checks and rollback zeroization. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-003-03'> C610AhciIoLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 10.4";
            clause = "Data Transfers";
            normType = "shall";
        }
        doc /* The driver header shall execute bounded reads, writes, and flushes with error zeroization. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-003-04'> C610AhciIrqAndHandoffLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 10.6 / 10.7";
            clause = "BIOS Handoff and Interrupts";
            normType = "shall";
        }
        doc /* The driver header shall isolate private handoff, zeroization, and interrupt helpers. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-004'> C610AhciRing3IsoReq {
        doc /* The Ring-3 adapter shall map AHCI MMIO and DMA solely via kernel capabilities. */
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 2";
            clause = "Memory-Mapped Isolation";
            normType = "shall";
        }
        subject profile : C610AhciProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-004-01'> C610AhciCapSlotsLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 2";
            clause = "Capability Slot Assignment";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall define fixed capability slots for MMIO and DMA frames. */
    }

    requirement def <'VICTORIOS-DRV-C610AHCI-004-02'> C610AhciMapHelperLeaf {
        @NormativeRef {
            'standard' = "Serial ATA AHCI 1.3.1";
            volume = "Section 2";
            clause = "Capability Mapping";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall map device frames and query physical DMA addresses via syscalls. */
    }

    dependency ahci_001_std from C610AhciDiscoveryReq to IntelC610PchDatasheet;
    dependency ahci_002_std from C610AhciBoundsAndHandoffReq to AhciSpec131;
    dependency ahci_003_std from C610AhciDriverOpsReq to AhciSpec131;
    dependency ahci_004_std from C610AhciRing3IsoReq to AhciSpec131;
}

package C610AhciBlocks {
    doc /* Structural contract for the freestanding Intel C610/X99 AHCI driver. */
    private import C610AhciTypes::*;
    private import C610AhciRequirements::*;

    part def C610AhciController {
        doc /* Freestanding Ring-3 AHCI driver for Intel C610/X99 and ICH9 controllers. */
        attribute profile : C610AhciProfile;
        assert satisfy requirement req001 : C610AhciDiscoveryReq by profile;
        assert satisfy requirement req002 : C610AhciBoundsAndHandoffReq by profile;
        assert satisfy requirement req003 : C610AhciDriverOpsReq by profile;
        assert satisfy requirement req004 : C610AhciRing3IsoReq by profile;
    }
}

package C610AhciVerification {
    doc /* Verification trace records for userspace/drivers/storage/intel/c610_ahci requirements. */
    private import C610AhciRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyC610Ahci001 {
        doc /* Parent trace for VICTORIOS-DRV-C610AHCI-001 discovery requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-001";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp, userspace/drivers/storage/intel/c610_ahci/src/C610AhciTypes.cpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciDiscoveryReq;
        }
    }

    verification def VerifyC610Ahci002 {
        doc /* Parent trace for VICTORIOS-DRV-C610AHCI-002 bounds and handoff requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-002";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp, userspace/drivers/storage/intel/c610_ahci/src/C610AhciTypes.cpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciBoundsAndHandoffReq;
        }
    }

    verification def VerifyC610Ahci003 {
        doc /* Parent trace for VICTORIOS-DRV-C610AHCI-003 driver operations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-003";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciDriver.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciDriverOpsReq;
        }
    }

    verification def VerifyC610Ahci004 {
        doc /* Parent trace auditing Ring-3 capability-confined AHCI mapping. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-004";
            subsystem = "c610_ahci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciRing3IsoReq;
        }
    }

    verification def TraceC610Ahci00101 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-001-01 to C610AhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-001-01";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-001";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciIdConstantsLeaf;
        }
    }

    verification def TraceC610Ahci00102 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-001-02 to C610AhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-001-02";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-001";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciPciOffsetsLeaf;
        }
    }

    verification def TraceC610Ahci00103 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-001-03 to C610AhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-001-03";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-001";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciDeviceInfoLeaf;
        }
    }

    verification def TraceC610Ahci00104 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-001-04 to C610AhciTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-001-04";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-001";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/src/C610AhciTypes.cpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciDiscoveryImplLeaf;
        }
    }

    verification def TraceC610Ahci00201 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-002-01 to C610AhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-002-01";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-002";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciHbaOffsetsLeaf;
        }
    }

    verification def TraceC610Ahci00202 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-002-02 to C610AhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-002-02";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-002";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciBitmasksLeaf;
        }
    }

    verification def TraceC610Ahci00203 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-002-03 to C610AhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-002-03";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-002";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciPortGeomLeaf;
        }
    }

    verification def TraceC610Ahci00204 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-002-04 to C610AhciTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-002-04";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-002";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciTypes.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciStatusEnumLeaf;
        }
    }

    verification def TraceC610Ahci00205 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-002-05 to C610AhciTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-002-05";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-002";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/src/C610AhciTypes.cpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciBoundsImplLeaf;
        }
    }

    verification def TraceC610Ahci00301 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-003-01 to C610AhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-003-01";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-003";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciDriver.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciProbeLeaf;
        }
    }

    verification def TraceC610Ahci00302 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-003-02 to C610AhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-003-02";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-003";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciDriver.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciInitLeaf;
        }
    }

    verification def TraceC610Ahci00303 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-003-03 to C610AhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-003-03";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-003";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciDriver.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciIoLeaf;
        }
    }

    verification def TraceC610Ahci00304 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-003-04 to C610AhciDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-003-04";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-003";
            subsystem = "c610_ahci";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciDriver.hpp";
            smtProof = "userspace/drivers/storage/intel/c610_ahci/verification/smt/c610_ahci_proof.py";
            bmcProof = "userspace/drivers/storage/intel/c610_ahci/verification/bmc/c610_ahci_bmc.cpp";
            tlaModel = "userspace/drivers/storage/intel/c610_ahci/verification/tla/C610Ahci.tla";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciIrqAndHandoffLeaf;
        }
    }

    verification def TraceC610Ahci00401 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-004-01 to C610AhciRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-004-01";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-004";
            subsystem = "c610_ahci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciCapSlotsLeaf;
        }
    }

    verification def TraceC610Ahci00402 {
        doc /* Traces VICTORIOS-DRV-C610AHCI-004-02 to C610AhciRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-C610AHCI-004-02";
            parentRequirementId = "VICTORIOS-DRV-C610AHCI-004";
            subsystem = "c610_ahci";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/storage/intel/c610_ahci/tests/C610AhciTest.cpp";
        }
        objective {
            verify requirement req : C610AhciMapHelperLeaf;
        }
    }
}
