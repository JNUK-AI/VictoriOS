package I801Standards {
    doc /* Normative hardware standards catalogue for userspace/drivers/smbus/intel/i801. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative hardware datasheet or bus specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item IntelC610PchDatasheet : NormativeSpecification {
        doc /* Intel C610/X99 PCH Datasheet defining Wellsburg SMBus registers and HOSTC flags. */
        :>> identifier = "Intel C610/X99 PCH Datasheet";
        :>> title = "Intel C610 Series Chipset and X99 Chipset Platform Controller Hub Datasheet";
        :>> version = "Volume 1";
        :>> uri = "https://www.intel.com/content/www/us/en/products/docs/chipsets/c610-x99-chipset-datasheet.html";
    }

    item SmbusSpec20 : NormativeSpecification {
        doc /* System Management Bus (SMBus) Specification 2.0 defining framing and block bounds. */
        :>> identifier = "SMBus Specification 2.0";
        :>> title = "System Management Bus Specification";
        :>> version = "2.0";
        :>> uri = "https://smbus.org/specs/smbus20.pdf";
    }
}

package I801Types {
    doc /* Lifecycle and safety profile types for the Intel I801 SMBus driver. */
    private import ScalarValues::*;

    enum def ControllerState {
        doc /* Monotonic lifecycle states for an Intel I801 SMBus controller instance. */
        enum uninitialized;
        enum idle;
        enum busy;
        enum killing;
        enum done;
        enum faulted;
    }

    attribute def I801ControllerProfile {
        doc /* Runtime safety flags governing PCI aperture validation, bounds, and isolation. */
        attribute lifecycle_state : ControllerState;
        attribute id_supported : Boolean;
        attribute io_base_valid : Boolean;
        attribute smi_disabled : Boolean;
        attribute target_addr_valid : Boolean;
        attribute spd_write_safe : Boolean;
        attribute poll_bounded : Boolean;
        attribute block_bounded : Boolean;
        attribute port_cap_confined : Boolean;
    }
}

package I801Requirements {
    doc /* Scoped requirements governing userspace/drivers/smbus/intel/i801. */
    private import I801Types::*;
    private import I801Standards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-I801-001'> I801DiscoveryAndApertureReq {
        doc /* The driver shall validate device identity and I/O aperture bounds before accessing hardware. */
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "SMBus PCI Configuration Registers";
            normType = "shall";
        }
        subject profile : I801ControllerProfile;
        require constraint {
            profile.id_supported and profile.io_base_valid and profile.smi_disabled
        }
    }

    requirement def <'VICTORIOS-DRV-I801-001-01'> I801PciIdConstantsLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "DID, VID, and SMB_BASE";
            normType = "shall";
        }
        doc /* The types header shall declare supported PCI identifiers and aperture alignment constants. */
    }

    requirement def <'VICTORIOS-DRV-I801-001-02'> I801PciConfigOffsetsLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "HOSTC Register";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and HOSTC control bitmasks. */
    }

    requirement def <'VICTORIOS-DRV-I801-001-03'> I801DeviceInfoStructLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "SMBus PCI Configuration Registers";
            normType = "shall";
        }
        doc /* The types header shall define a fixed-size record holding discovered controller metadata. */
    }

    requirement def <'VICTORIOS-DRV-I801-001-04'> I801ApertureValidationImplLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "SMB_BASE and HOSTC";
            normType = "shall";
        }
        doc /* The types implementation shall decode BAR4 safely while disabling SMI and I2C modes. */
    }

    requirement def <'VICTORIOS-DRV-I801-002'> I801AddressAndStatusSafetyReq {
        doc /* The driver shall enforce SMBus target address bounds, SPD protection, and status classification. */
        @NormativeRef {
            'standard' = "SMBus Specification 2.0";
            volume = "Section 5";
            clause = "Address Space and Bus Protocols";
            normType = "shall";
        }
        subject profile : I801ControllerProfile;
        require constraint {
            profile.target_addr_valid and profile.spd_write_safe and profile.block_bounded
        }
    }

    requirement def <'VICTORIOS-DRV-I801-002-01'> I801HostRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "SMBus I/O Register Map";
            normType = "shall";
        }
        doc /* The types header shall declare byte offsets for SMBus host I/O registers. */
    }

    requirement def <'VICTORIOS-DRV-I801-002-02'> I801StatusBitmasksLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "HST_STS Register";
            normType = "shall";
        }
        doc /* The types header shall declare bitmasks for all HST_STS status flags. */
    }

    requirement def <'VICTORIOS-DRV-I801-002-03'> I801ControlBitmasksLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "HST_CNT and AUX_CTL Registers";
            normType = "shall";
        }
        doc /* The types header shall declare command, auxiliary status, and buffer control bitmasks. */
    }

    requirement def <'VICTORIOS-DRV-I801-002-04'> I801StatusEnumLeaf {
        @NormativeRef {
            'standard' = "SMBus Specification 2.0";
            volume = "Section 5";
            clause = "Error Reporting";
            normType = "shall";
        }
        doc /* The types header shall enumerate typed outcome codes for SMBus transactions. */
    }

    requirement def <'VICTORIOS-DRV-I801-002-05'> I801BoundsAndBlockBufferLeaf {
        @NormativeRef {
            'standard' = "SMBus Specification 2.0";
            volume = "Section 5.5";
            clause = "Block Read and Write Bounds";
            normType = "shall";
        }
        doc /* The types header shall define bounded address ranges, polling limits, and block storage. */
    }

    requirement def <'VICTORIOS-DRV-I801-002-06'> I801AddressStatusImplLeaf {
        @NormativeRef {
            'standard' = "SMBus Specification 2.0";
            volume = "Section 5";
            clause = "Address Encoding and Error Precedence";
            normType = "shall";
        }
        doc /* The types implementation shall validate target addresses, block SPD writes, and classify status. */
    }

    requirement def <'VICTORIOS-DRV-I801-003'> I801BoundedControllerOpsReq {
        doc /* The driver shall execute bounded SMBus transfers with fail-closed abort recovery. */
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "SMBus Operational Model";
            normType = "shall";
        }
        subject profile : I801ControllerProfile;
        require constraint {
            profile.poll_bounded and profile.block_bounded and profile.io_base_valid
        }
    }

    requirement def <'VICTORIOS-DRV-I801-003-01'> I801ProbeAndInitLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "Controller Initialisation";
            normType = "shall";
        }
        doc /* The driver header shall declare PCI probing and fail-closed initialisation methods. */
    }

    requirement def <'VICTORIOS-DRV-I801-003-02'> I801ScalarTransfersLeaf {
        @NormativeRef {
            'standard' = "SMBus Specification 2.0";
            volume = "Section 5.5";
            clause = "Quick, Byte, and Word Protocols";
            normType = "shall";
        }
        doc /* The driver header shall implement quick, byte, byte-data, and word-data SMBus transfers. */
    }

    requirement def <'VICTORIOS-DRV-I801-003-03'> I801BlockAndSemaphoreLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "32-Byte Block Buffer and INUSE_STS";
            normType = "shall";
        }
        doc /* The driver header shall implement bounded block transfers and bus semaphore acquisition. */
    }

    requirement def <'VICTORIOS-DRV-I801-003-04'> I801PrivateEngineHelpersLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "HST_CNT KILL Recovery";
            normType = "shall";
        }
        doc /* The driver header shall isolate private polling, abort, status-clear, and state fields. */
    }

    requirement def <'VICTORIOS-DRV-I801-004'> I801Ring3CapabilityIsolationReq {
        doc /* The Ring-3 adapter shall route every port access through kernel capability syscalls. */
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "I/O Port Space Isolation";
            normType = "shall";
        }
        subject profile : I801ControllerProfile;
        require constraint {
            profile.port_cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-I801-004-01'> I801PortReadAdapterLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "I/O Port Read Access";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall confine port byte reads to one capability slot. */
    }

    requirement def <'VICTORIOS-DRV-I801-004-02'> I801PortWriteAdapterLeaf {
        @NormativeRef {
            'standard' = "Intel C610/X99 PCH Datasheet";
            volume = "Volume 1";
            clause = "I/O Port Write Access";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall confine port byte writes to one capability slot. */
    }

    dependency i801_001_std from I801DiscoveryAndApertureReq to IntelC610PchDatasheet;
    dependency i801_002_std from I801AddressAndStatusSafetyReq to SmbusSpec20;
    dependency i801_003_std from I801BoundedControllerOpsReq to IntelC610PchDatasheet, SmbusSpec20;
    dependency i801_004_std from I801Ring3CapabilityIsolationReq to IntelC610PchDatasheet;
}

package I801Blocks {
    doc /* Structural contract for the freestanding Intel I801 SMBus controller driver. */
    private import I801Types::*;
    private import I801Requirements::*;

    part def I801SmbusController {
        doc /* Freestanding Ring-3 controller driver for Intel C610/X99 and ICH9 SMBus devices. */
        attribute profile : I801ControllerProfile;
        assert satisfy requirement req001 : I801DiscoveryAndApertureReq by profile;
        assert satisfy requirement req002 : I801AddressAndStatusSafetyReq by profile;
        assert satisfy requirement req003 : I801BoundedControllerOpsReq by profile;
        assert satisfy requirement req004 : I801Ring3CapabilityIsolationReq by profile;
    }
}

package I801Verification {
    doc /* Verification trace records for userspace/drivers/smbus/intel/i801 requirements. */
    private import I801Requirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyI801001 {
        doc /* Parent trace for VICTORIOS-DRV-I801-001 discovery and aperture requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp, userspace/drivers/smbus/intel/i801/src/I801Types.cpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801DiscoveryAndApertureReq;
        }
    }

    verification def VerifyI801002 {
        doc /* Parent trace for VICTORIOS-DRV-I801-002 address and status safety requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-002";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp, userspace/drivers/smbus/intel/i801/src/I801Types.cpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801AddressAndStatusSafetyReq;
        }
    }

    verification def VerifyI801003 {
        doc /* Parent trace for VICTORIOS-DRV-I801-003 bounded controller operations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-003";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801BoundedControllerOpsReq;
        }
    }

    verification def VerifyI801004 {
        doc /* Parent trace auditing Ring-3 capability-confined port I/O isolation. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-004";
            subsystem = "i801";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Ring3PortIo.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801Ring3CapabilityIsolationReq;
        }
    }

    verification def TraceI80100101 {
        doc /* Traces VICTORIOS-DRV-I801-001-01 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001-01";
            parentRequirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801PciIdConstantsLeaf;
        }
    }

    verification def TraceI80100102 {
        doc /* Traces VICTORIOS-DRV-I801-001-02 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001-02";
            parentRequirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801PciConfigOffsetsLeaf;
        }
    }

    verification def TraceI80100103 {
        doc /* Traces VICTORIOS-DRV-I801-001-03 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001-03";
            parentRequirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801DeviceInfoStructLeaf;
        }
    }

    verification def TraceI80100104 {
        doc /* Traces VICTORIOS-DRV-I801-001-04 to I801Types.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-001-04";
            parentRequirementId = "VICTORIOS-DRV-I801-001";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/src/I801Types.cpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801ApertureValidationImplLeaf;
        }
    }

    verification def TraceI80100201 {
        doc /* Traces VICTORIOS-DRV-I801-002-01 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-002-01";
            parentRequirementId = "VICTORIOS-DRV-I801-002";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801HostRegOffsetsLeaf;
        }
    }

    verification def TraceI80100202 {
        doc /* Traces VICTORIOS-DRV-I801-002-02 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-002-02";
            parentRequirementId = "VICTORIOS-DRV-I801-002";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801StatusBitmasksLeaf;
        }
    }

    verification def TraceI80100203 {
        doc /* Traces VICTORIOS-DRV-I801-002-03 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-002-03";
            parentRequirementId = "VICTORIOS-DRV-I801-002";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801ControlBitmasksLeaf;
        }
    }

    verification def TraceI80100204 {
        doc /* Traces VICTORIOS-DRV-I801-002-04 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-002-04";
            parentRequirementId = "VICTORIOS-DRV-I801-002";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801StatusEnumLeaf;
        }
    }

    verification def TraceI80100205 {
        doc /* Traces VICTORIOS-DRV-I801-002-05 to I801Types.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-002-05";
            parentRequirementId = "VICTORIOS-DRV-I801-002";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Types.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801BoundsAndBlockBufferLeaf;
        }
    }

    verification def TraceI80100206 {
        doc /* Traces VICTORIOS-DRV-I801-002-06 to I801Types.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-002-06";
            parentRequirementId = "VICTORIOS-DRV-I801-002";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/src/I801Types.cpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801AddressStatusImplLeaf;
        }
    }

    verification def TraceI80100301 {
        doc /* Traces VICTORIOS-DRV-I801-003-01 to I801Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-003-01";
            parentRequirementId = "VICTORIOS-DRV-I801-003";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801ProbeAndInitLeaf;
        }
    }

    verification def TraceI80100302 {
        doc /* Traces VICTORIOS-DRV-I801-003-02 to I801Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-003-02";
            parentRequirementId = "VICTORIOS-DRV-I801-003";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801ScalarTransfersLeaf;
        }
    }

    verification def TraceI80100303 {
        doc /* Traces VICTORIOS-DRV-I801-003-03 to I801Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-003-03";
            parentRequirementId = "VICTORIOS-DRV-I801-003";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801BlockAndSemaphoreLeaf;
        }
    }

    verification def TraceI80100304 {
        doc /* Traces VICTORIOS-DRV-I801-003-04 to I801Driver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-003-04";
            parentRequirementId = "VICTORIOS-DRV-I801-003";
            subsystem = "i801";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Driver.hpp";
            smtProof = "userspace/drivers/smbus/intel/i801/verification/smt/i801_proof.py";
            bmcProof = "userspace/drivers/smbus/intel/i801/verification/bmc/i801_bmc.cpp";
            tlaModel = "userspace/drivers/smbus/intel/i801/verification/tla/I801.tla";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801PrivateEngineHelpersLeaf;
        }
    }

    verification def TraceI80100401 {
        doc /* Traces VICTORIOS-DRV-I801-004-01 to I801Ring3PortIo.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-004-01";
            parentRequirementId = "VICTORIOS-DRV-I801-004";
            subsystem = "i801";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Ring3PortIo.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801PortReadAdapterLeaf;
        }
    }

    verification def TraceI80100402 {
        doc /* Traces VICTORIOS-DRV-I801-004-02 to I801Ring3PortIo.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-I801-004-02";
            parentRequirementId = "VICTORIOS-DRV-I801-004";
            subsystem = "i801";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Ring3PortIo.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/smbus/intel/i801/tests/I801Test.cpp";
        }
        objective {
            verify requirement req : I801PortWriteAdapterLeaf;
        }
    }
}
