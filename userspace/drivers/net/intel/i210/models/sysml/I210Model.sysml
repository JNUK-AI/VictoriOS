package I210Standards {
    doc /* Normative hardware standards catalogue for userspace/drivers/net/intel/i210. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative network controller datasheet. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item IntelI210Datasheet : NormativeSpecification {
        doc /* Intel Ethernet Controller I210 Datasheet defining registers, rings, and MSI-X. */
        :>> identifier = "Intel Ethernet Controller I210 Datasheet";
        :>> title = "Intel Ethernet Controller I210 Datasheet";
        :>> version = "Rev. 3.7";
        :>> uri = "https://www.intel.com/content/www/us/en/products/docs/network-io/ethernet-controllers/i210-datasheet.html";
    }
}

package I210Types {
    doc /* Lifecycle and safety profile types for the Intel I210 Gigabit Ethernet driver. */
    private import ScalarValues::*;

    enum def ControllerState {
        doc /* Lifecycle states for one Intel I210 network controller instance. */
        enum uninitialized;
        enum resetting;
        enum ready;
        enum error;
    }

    attribute def I210Profile {
        doc /* Runtime safety flags governing PCI identity, BAR decoding, DMA rings, and isolation. */
        attribute lifecycle_state : ControllerState;
        attribute id_supported : Boolean;
        attribute bar_valid : Boolean;
        attribute mac_valid : Boolean;
        attribute dma_bounded : Boolean;
        attribute cap_confined : Boolean;
    }
}

package I210Requirements {
    doc /* Scoped requirements governing userspace/drivers/net/intel/i210. */
    private import I210Types::*;
    private import I210Standards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-I210-001'> I210DiscoveryReq {
        doc /* The driver shall validate Intel I210 identity, MMIO BAR alignment, and command masking. */
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4";
            normType = "shall";
        }
        subject profile : I210Profile;
        require constraint {
            profile.id_supported and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-I210-001-01'> I210IdConstantsLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4.1";
            normType = "shall";
        }
        doc /* The types header shall declare supported Intel I210 device identifiers and aperture sizes. */
    }

    requirement def <'VICTORIOS-DRV-I210-001-02'> I210PciOffsetsLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4.2";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and command control masks. */
    }

    requirement def <'VICTORIOS-DRV-I210-001-03'> I210DeviceInfoLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4";
            normType = "shall";
        }
        doc /* The types header shall define a fixed-size record holding discovered NIC coordinates. */
    }

    requirement def <'VICTORIOS-DRV-I210-001-04'> I210DiscoveryImplLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4";
            normType = "shall";
        }
        doc /* The types implementation shall validate IDs, MMIO BARs, and command status masks. */
    }

    requirement def <'VICTORIOS-DRV-I210-002'> I210RingAndFrameSafetyReq {
        doc /* The driver shall validate MAC addresses, DMA ring layouts, and Ethernet frame lengths. */
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 7.1 / 7.2";
            normType = "shall";
        }
        subject profile : I210Profile;
        require constraint {
            profile.mac_valid and profile.dma_bounded
        }
    }

    requirement def <'VICTORIOS-DRV-I210-002-01'> I210RegOffsetsLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 8.2";
            normType = "shall";
        }
        doc /* The types header shall declare register offsets for control, rings, and interrupts. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-02'> I210BitmasksLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 8.2";
            normType = "shall";
        }
        doc /* The types header shall declare control, status, and descriptor flag bitmasks. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-03'> I210DescriptorsLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 7.1.4 / 7.2.2";
            normType = "shall";
        }
        doc /* The types header shall define packed 16-byte RX and TX descriptor structures. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-04'> I210StatusEnumLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 4.6";
            normType = "shall";
        }
        doc /* The types header shall enumerate typed outcome codes for NIC operations. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-05'> I210ValidatorsImplLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 7.1 / 7.2";
            normType = "shall";
        }
        doc /* The types implementation shall validate MACs, ring alignment, and frame lengths. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-06'> I210ExtRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 8.2";
            normType = "shall";
        }
        doc /* The types header shall declare extended interrupt, address, and RX base register offsets. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-07'> I210QueueRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 8.2";
            normType = "shall";
        }
        doc /* The types header shall declare RX tail, TX queue, and INVM register offsets. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-08'> I210DescBitmasksLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 7.1 / 7.2";
            normType = "shall";
        }
        doc /* The types header shall declare descriptor command, status, and ring sizing constants. */
    }

    requirement def <'VICTORIOS-DRV-I210-002-09'> I210PoolLayoutLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 7.1 / 7.2";
            normType = "shall";
        }
        doc /* The types header shall declare frame limit, DMA pool, and polling constants. */
    }

    requirement def <'VICTORIOS-DRV-I210-003'> I210DriverOpsReq {
        doc /* The driver shall execute bounded reset, ring setup, and safe frame transfers. */
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 4.6";
            normType = "shall";
        }
        subject profile : I210Profile;
        require constraint {
            profile.bar_valid and profile.mac_valid and profile.dma_bounded
        }
    }

    requirement def <'VICTORIOS-DRV-I210-003-01'> I210ProbeLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4";
            normType = "shall";
        }
        doc /* The driver header shall probe dual I210 controllers across reachable PCI buses. */
    }

    requirement def <'VICTORIOS-DRV-I210-003-02'> I210InitLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 4.6";
            normType = "shall";
        }
        doc /* The driver header shall perform bounded reset, MAC read, and ring initialisation. */
    }

    requirement def <'VICTORIOS-DRV-I210-003-03'> I210TxRxLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 7.1 / 7.2";
            normType = "shall";
        }
        doc /* The driver header shall transmit and receive bounded Ethernet frames with zeroing. */
    }

    requirement def <'VICTORIOS-DRV-I210-003-04'> I210IrqAndHelpersLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 8.8";
            normType = "shall";
        }
        doc /* The driver header shall isolate interrupt control, link checks, and private helpers. */
    }

    requirement def <'VICTORIOS-DRV-I210-003-05'> I210QueueRollbackLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 4.6.5 / 7.2";
            normType = "shall";
        }
        doc /* The driver header shall disable queues and reset on queue-enable timeout. */
    }

    requirement def <'VICTORIOS-DRV-I210-004'> I210Ring3IsoReq {
        doc /* The Ring-3 adapter shall map I210 MMIO and DMA solely via kernel capabilities. */
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4";
            normType = "shall";
        }
        subject profile : I210Profile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-I210-004-01'> I210CapSlotsLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall declare capability slots for I210 MMIO and DMA frames. */
    }

    requirement def <'VICTORIOS-DRV-I210-004-02'> I210MapAdapterLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 9.4";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall map device frames and query physical DMA addresses safely. */
    }

    dependency i210_001_std from I210DiscoveryReq to IntelI210Datasheet;
    dependency i210_002_std from I210RingAndFrameSafetyReq to IntelI210Datasheet;
    dependency i210_003_std from I210DriverOpsReq to IntelI210Datasheet;
    dependency i210_004_std from I210Ring3IsoReq to IntelI210Datasheet;
}

package I210Blocks {
    doc /* Structural contract for the freestanding Intel I210 Gigabit Ethernet driver. */
    private import I210Types::*;
    private import I210Requirements::*;

    part def I210Controller {
        doc /* Freestanding Ring-3 driver for dual Intel I210 Gigabit Ethernet controllers. */
        attribute profile : I210Profile;
        assert satisfy requirement req001 : I210DiscoveryReq by profile;
        assert satisfy requirement req002 : I210RingAndFrameSafetyReq by profile;
        assert satisfy requirement req003 : I210DriverOpsReq by profile;
        assert satisfy requirement req004 : I210Ring3IsoReq by profile;
    }
}

package I210Verification {
    doc /* Verification trace records for userspace/drivers/net/intel/i210 requirements. */
    private import I210Requirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyI210001 {
        doc /* Parent trace for VICTORIOS-DRV-I210-001 discovery requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-001";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp, userspace/drivers/net/intel/i210/src/I210Types.cpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210DiscoveryReq;
        }
    }

    verification def VerifyI210002 {
        doc /* Parent trace for VICTORIOS-DRV-I210-002 ring and frame requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp, userspace/drivers/net/intel/i210/src/I210Types.cpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210RingAndFrameSafetyReq;
        }
    }

    verification def VerifyI210003 {
        doc /* Parent trace for VICTORIOS-DRV-I210-003 driver operations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-003";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Driver.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210DriverOpsReq;
        }
    }

    verification def VerifyI210004 {
        doc /* Parent trace auditing Ring-3 capability-confined I210 mapping. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-004";
            subsystem = "i210";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Ring3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210Ring3IsoReq;
        }
    }

    verification def TraceI21000101 {
        doc /* Traces VICTORIOS-DRV-I210-001-01 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-001-01";
            parentRequirementId = "VICTORIOS-DRV-I210-001";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210IdConstantsLeaf;
        }
    }

    verification def TraceI21000102 {
        doc /* Traces VICTORIOS-DRV-I210-001-02 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-001-02";
            parentRequirementId = "VICTORIOS-DRV-I210-001";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210PciOffsetsLeaf;
        }
    }

    verification def TraceI21000103 {
        doc /* Traces VICTORIOS-DRV-I210-001-03 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-001-03";
            parentRequirementId = "VICTORIOS-DRV-I210-001";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210DeviceInfoLeaf;
        }
    }

    verification def TraceI21000104 {
        doc /* Traces VICTORIOS-DRV-I210-001-04 to I210Types.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-001-04";
            parentRequirementId = "VICTORIOS-DRV-I210-001";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/src/I210Types.cpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210DiscoveryImplLeaf;
        }
    }

    verification def TraceI21000201 {
        doc /* Traces VICTORIOS-DRV-I210-002-01 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-01";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210RegOffsetsLeaf;
        }
    }

    verification def TraceI21000202 {
        doc /* Traces VICTORIOS-DRV-I210-002-02 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-02";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210BitmasksLeaf;
        }
    }

    verification def TraceI21000203 {
        doc /* Traces VICTORIOS-DRV-I210-002-03 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-03";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210DescriptorsLeaf;
        }
    }

    verification def TraceI21000204 {
        doc /* Traces VICTORIOS-DRV-I210-002-04 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-04";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210StatusEnumLeaf;
        }
    }

    verification def TraceI21000205 {
        doc /* Traces VICTORIOS-DRV-I210-002-05 to I210Types.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-05";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/src/I210Types.cpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210ValidatorsImplLeaf;
        }
    }

    verification def TraceI21000206 {
        doc /* Traces VICTORIOS-DRV-I210-002-06 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-06";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210ExtRegOffsetsLeaf;
        }
    }

    verification def TraceI21000207 {
        doc /* Traces VICTORIOS-DRV-I210-002-07 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-07";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210QueueRegOffsetsLeaf;
        }
    }

    verification def TraceI21000208 {
        doc /* Traces VICTORIOS-DRV-I210-002-08 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-08";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210DescBitmasksLeaf;
        }
    }

    verification def TraceI21000209 {
        doc /* Traces VICTORIOS-DRV-I210-002-09 to I210Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-002-09";
            parentRequirementId = "VICTORIOS-DRV-I210-002";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Types.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210PoolLayoutLeaf;
        }
    }

    verification def TraceI21000301 {
        doc /* Traces VICTORIOS-DRV-I210-003-01 to I210Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-003-01";
            parentRequirementId = "VICTORIOS-DRV-I210-003";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Driver.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210ProbeLeaf;
        }
    }

    verification def TraceI21000302 {
        doc /* Traces VICTORIOS-DRV-I210-003-02 to I210Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-003-02";
            parentRequirementId = "VICTORIOS-DRV-I210-003";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Driver.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210InitLeaf;
        }
    }

    verification def TraceI21000303 {
        doc /* Traces VICTORIOS-DRV-I210-003-03 to I210Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-003-03";
            parentRequirementId = "VICTORIOS-DRV-I210-003";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Driver.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210TxRxLeaf;
        }
    }

    verification def TraceI21000304 {
        doc /* Traces VICTORIOS-DRV-I210-003-04 to I210Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-003-04";
            parentRequirementId = "VICTORIOS-DRV-I210-003";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Driver.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210IrqAndHelpersLeaf;
        }
    }

    verification def TraceI21000401 {
        doc /* Traces VICTORIOS-DRV-I210-004-01 to I210Ring3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-004-01";
            parentRequirementId = "VICTORIOS-DRV-I210-004";
            subsystem = "i210";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Ring3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210CapSlotsLeaf;
        }
    }

    verification def TraceI21000402 {
        doc /* Traces VICTORIOS-DRV-I210-004-02 to I210Ring3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-004-02";
            parentRequirementId = "VICTORIOS-DRV-I210-004";
            subsystem = "i210";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Ring3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210MapAdapterLeaf;
        }
    }

    verification def TraceI21000305 {
        doc /* Traces VICTORIOS-DRV-I210-003-05 to I210Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I210-003-05";
            parentRequirementId = "VICTORIOS-DRV-I210-003";
            subsystem = "i210";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/net/intel/i210/include/net/intel/i210/I210Driver.hpp";
            smtProof = "userspace/drivers/net/intel/i210/verification/smt/i210_proof.py";
            bmcProof = "userspace/drivers/net/intel/i210/verification/bmc/i210_bmc.cpp";
            tlaModel = "userspace/drivers/net/intel/i210/verification/tla/I210.tla";
            runtimeTest = "userspace/drivers/net/intel/i210/tests/I210Test.cpp";
        }
        objective {
            verify requirement req : I210QueueRollbackLeaf;
        }
    }
}
