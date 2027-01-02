package EllesmereStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/gpu/amd/ellesmere. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative GPU specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item AmdGcn3RegGuide : NormativeSpecification {
        doc /* AMD Sea Islands and GCN3 Register Reference Guide covering Polaris and DCE 11.2. */
        :>> identifier = "AMD Sea Islands / GCN3 Register Reference Guide";
        :>> title = "AMD Sea Islands / GCN3 Register Reference Guide";
        :>> version = "Polaris / GFX8";
        :>> uri = "https://www.amd.com/content/dam/amd/en/documents/radeon-tech-docs/programmer-references/AMD_Sea_Islands_Register_Reference_Guide.pdf";
    }

    item AmdGcn3Isa : NormativeSpecification {
        doc /* AMD GCN3 Instruction Set Architecture covering GFX8 and PM4 packets. */
        :>> identifier = "AMD GCN3 Instruction Set Architecture";
        :>> title = "AMD GCN3 Instruction Set Architecture Reference Guide";
        :>> version = "GFX8";
        :>> uri = "https://www.amd.com/content/dam/amd/en/documents/radeon-tech-docs/instruction-set-architectures/gcn3-instruction-set-architecture.pdf";
    }

    item KhronosOpenCl12 : NormativeSpecification {
        doc /* Khronos OpenCL 1.2 specification governing device topology and NDRange dispatch. */
        :>> identifier = "Khronos OpenCL Specification";
        :>> title = "The OpenCL Specification";
        :>> version = "Version 1.2";
        :>> uri = "https://registry.khronos.org/OpenCL/specs/opencl-1.2.pdf";
    }
}

package EllesmereTypes {
    doc /* Lifecycle and safety profile types for the AMD Ellesmere RX 480 driver. */
    private import ScalarValues::*;

    enum def GpuState {
        doc /* Lifecycle states for one AMD Ellesmere GPU instance. */
        enum uninitialized;
        enum init;
        enum ready;
        enum resetting;
        enum error;
    }

    attribute def EllesmereProfile {
        doc /* Runtime safety flags governing BAR decoding, AtomBIOS, GPUVM, rings, and OpenCL. */
        attribute lifecycle_state : GpuState;
        attribute bar_valid : Boolean;
        attribute vbios_safe : Boolean;
        attribute gpuvm_disjoint : Boolean;
        attribute rings_bounded : Boolean;
        attribute display_safe : Boolean;
        attribute opencl_safe : Boolean;
        attribute cap_confined : Boolean;
    }
}

package EllesmereRequirements {
    doc /* Scoped requirements governing userspace/drivers/gpu/amd/ellesmere. */
    private import EllesmereTypes::*;
    private import EllesmereStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-ELLESMERE-001'> EllesmereInitReq {
        doc /* The driver shall validate PCIe BARs, parse AtomBIOS safely, and preserve GOP scanout. */
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "PCIe BAR and AtomBIOS ROM";
            normType = "shall";
        }
        subject profile : EllesmereProfile;
        require constraint {
            profile.bar_valid and profile.vbios_safe
        }
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-001-01'> EllesmereIdsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "PCIe Device IDs";
            normType = "shall";
        }
        doc /* The types header shall declare AMD Ellesmere device IDs and BAR sizes. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-001-02'> EllesmerePciOffsetsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "PCI Configuration Registers";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and command masks. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-001-03'> EllesmereDeviceInfoLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "PCIe Aperture Metadata";
            normType = "shall";
        }
        doc /* The types header shall declare status codes and device aperture metadata. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-001-04'> EllesmereBarImplLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "BAR Decoding";
            normType = "shall";
        }
        doc /* The types implementation shall validate AMD IDs and decode BAR0, BAR2, and BAR5. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-001-05'> EllesmereVbiosLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "AtomBIOS ROM Header";
            normType = "shall";
        }
        doc /* The VBIOS header shall parse AtomBIOS headers with full bounds checks. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-001-06'> EllesmereGopLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "GOP Scanout Preservation";
            normType = "shall";
        }
        doc /* The VBIOS header shall validate GOP scanout regions inside BAR0. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-002'> EllesmereMmReq {
        doc /* The driver shall isolate VRAM carve-outs, encode GPUVM PTEs, and bound SMC access. */
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "GPUVM and SMC Registers";
            normType = "shall";
        }
        subject profile : EllesmereProfile;
        require constraint {
            profile.gpuvm_disjoint and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-002-01'> EllesmereMmRegsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "SMC and SRBM Registers";
            normType = "shall";
        }
        doc /* The types header shall declare SRBM, SMC, and VM register offsets. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-002-02'> EllesmereGpuVmFlagsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "GPUVM PTE Format";
            normType = "shall";
        }
        doc /* The memory header shall declare GPUVM page-table flag bits and masks. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-002-03'> EllesmereMmImplLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "GPUVM and Carve-Out Allocation";
            normType = "shall";
        }
        doc /* The memory module shall encode PTEs, check MMIO bounds, and allocate carve-outs. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-002-04'> EllesmereSmcAccessLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "SMC Indirect Window";
            normType = "shall";
        }
        doc /* The memory header shall guard SMC indirect reads and writes. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-002-05'> EllesmereHqdRegsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "MEC HQD and Doorbell Registers";
            normType = "shall";
        }
        doc /* The types header shall declare MEC HQD and doorbell register offsets. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-003'> EllesmereRingsReq {
        doc /* The driver shall build PM4 packets, manage rings, emit fences, and reset engines. */
        @NormativeRef {
            'standard' = "AMD GCN3 Instruction Set Architecture";
            volume = "GFX8";
            clause = "PM4 Packets and Command Submission";
            normType = "shall";
        }
        subject profile : EllesmereProfile;
        require constraint {
            profile.rings_bounded and profile.gpuvm_disjoint
        }
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-003-01'> EllesmerePm4ConstLeaf {
        @NormativeRef {
            'standard' = "AMD GCN3 Instruction Set Architecture";
            volume = "GFX8";
            clause = "PM4 Type-3 Opcodes";
            normType = "shall";
        }
        doc /* The rings header shall declare PM4 Type-3 opcodes and ring bounds. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-003-02'> EllesmereRingOpsLeaf {
        @NormativeRef {
            'standard' = "AMD GCN3 Instruction Set Architecture";
            volume = "GFX8";
            clause = "Command Ring Submission";
            normType = "shall";
        }
        doc /* The rings header shall append PM4 packets with wrap padding and EOP fences. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-003-03'> EllesmereDriverProbeLeaf {
        @NormativeRef {
            'standard' = "AMD GCN3 Instruction Set Architecture";
            volume = "GFX8";
            clause = "Device Discovery";
            normType = "shall";
        }
        doc /* The driver header shall probe AMD Ellesmere across reachable PCI buses. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-003-04'> EllesmereDriverControlLeaf {
        @NormativeRef {
            'standard' = "AMD GCN3 Instruction Set Architecture";
            volume = "GFX8";
            clause = "Engine Lifecycle and Soft Reset";
            normType = "shall";
        }
        doc /* The driver header shall orchestrate init, submissions, fences, and soft resets. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-003-05'> EllesmereMecHwRingLeaf {
        @NormativeRef {
            'standard' = "AMD GCN3 Instruction Set Architecture";
            volume = "GFX8";
            clause = "Hardware-Visible MEC Ring and Writeback Fence";
            normType = "shall";
        }
        doc /* The rings header shall bind hardware-visible MEC DMA rings and poll writeback fences. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-003-06'> EllesmereMecHwSubmitLeaf {
        @NormativeRef {
            'standard' = "AMD GCN3 Instruction Set Architecture";
            volume = "GFX8";
            clause = "HQD Configuration and Doorbell Submission";
            normType = "shall";
        }
        doc /* The driver header shall program HQD registers, ring doorbells, and wait for fences. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-004'> EllesmereDisplayReq {
        doc /* The driver shall configure DCE 11.2 primary surfaces and export framebuffer geometry. */
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / DCE 11.2";
            clause = "Display Controller Engine";
            normType = "shall";
        }
        subject profile : EllesmereProfile;
        require constraint {
            profile.display_safe and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-004-01'> EllesmereDceRegsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / DCE 11.2";
            clause = "Primary Surface Registers";
            normType = "shall";
        }
        doc /* The display header shall declare DCE 11.2 register offsets and mode descriptors. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-004-02'> EllesmereDceOpsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / DCE 11.2";
            clause = "Mode Validation and Export";
            normType = "shall";
        }
        doc /* The display header shall program primary surfaces and export FramebufferSurface. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-004-03'> EllesmereDceTimingRegsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / DCE 11.2";
            clause = "CRTC, MC, and HPD Registers";
            normType = "shall";
        }
        doc /* The display header shall declare DCE 11.2 CRTC, MC, and HPD register offsets. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-004-04'> EllesmereDcePipeProbeLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / DCE 11.2";
            clause = "Pipe Probing and Page Flipping";
            normType = "shall";
        }
        doc /* The display header shall probe active DCE 11.2 pipes and flip primary surfaces safely. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-004-05'> EllesmereDriverDisplayLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / DCE 11.2";
            clause = "Driver Display Controls";
            normType = "shall";
        }
        doc /* The driver header shall expose DCE 11.2 pipe inspection and primary surface page flips. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-005'> EllesmereOpenClReq {
        doc /* The driver shall expose an OpenCL topology and generation-tagged dispatch bridge. */
        @NormativeRef {
            'standard' = "Khronos OpenCL Specification";
            volume = "Version 1.2";
            clause = "Device Topology and NDRange Dispatch";
            normType = "shall";
        }
        subject profile : EllesmereProfile;
        require constraint {
            profile.opencl_safe and profile.rings_bounded
        }
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-005-01'> EllesmereOclTypesLeaf {
        @NormativeRef {
            'standard' = "Khronos OpenCL Specification";
            volume = "Version 1.2";
            clause = "CL_DEVICE_TOPOLOGY_AMD";
            normType = "shall";
        }
        doc /* The OpenCL bridge header shall define the 24-byte AMD topology and dispatch types. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-005-02'> EllesmereOclBridgeLeaf {
        @NormativeRef {
            'standard' = "Khronos OpenCL Specification";
            volume = "Version 1.2";
            clause = "NDRange Kernel Dispatch";
            normType = "shall";
        }
        doc /* The OpenCL bridge header shall validate handles and lower dispatches into MEC packets. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-006'> EllesmereRing3IsoReq {
        doc /* The Ring-3 adapter shall map GPU BARs and DMA solely via kernel capabilities. */
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "Capability Isolation";
            normType = "shall";
        }
        subject profile : EllesmereProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-006-01'> EllesmereCapSlotsLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "Capability Slot Layout";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall declare fixed capability slots for GPU apertures. */
    }

    requirement def <'VICTORIOS-DRV-ELLESMERE-006-02'> EllesmereMapAdapterLeaf {
        @NormativeRef {
            'standard' = "AMD Sea Islands / GCN3 Register Reference Guide";
            volume = "Polaris / GFX8";
            clause = "Capability Mapping";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall map device apertures and query physical DMA addresses safely. */
    }

    dependency ell_001_std from EllesmereInitReq to AmdGcn3RegGuide;
    dependency ell_002_std from EllesmereMmReq to AmdGcn3RegGuide;
    dependency ell_003_std from EllesmereRingsReq to AmdGcn3Isa;
    dependency ell_004_std from EllesmereDisplayReq to AmdGcn3RegGuide;
    dependency ell_005_std from EllesmereOpenClReq to KhronosOpenCl12;
    dependency ell_006_std from EllesmereRing3IsoReq to AmdGcn3RegGuide;
}

package EllesmereBlocks {
    doc /* Structural contract for the freestanding AMD Ellesmere RX 480 GPU driver. */
    private import EllesmereTypes::*;
    private import EllesmereRequirements::*;

    part def EllesmereController {
        doc /* Freestanding Ring-3 AMD Ellesmere GPU driver covering init through OpenCL. */
        attribute profile : EllesmereProfile;
        assert satisfy requirement req001 : EllesmereInitReq by profile;
        assert satisfy requirement req002 : EllesmereMmReq by profile;
        assert satisfy requirement req003 : EllesmereRingsReq by profile;
        assert satisfy requirement req004 : EllesmereDisplayReq by profile;
        assert satisfy requirement req005 : EllesmereOpenClReq by profile;
        assert satisfy requirement req006 : EllesmereRing3IsoReq by profile;
    }
}

package EllesmereVerification {
    doc /* Verification trace records for userspace/drivers/gpu/amd/ellesmere requirements. */
    private import EllesmereRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyEllesmere001 {
        doc /* Parent trace for VICTORIOS-DRV-ELLESMERE-001 init requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-001";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp, userspace/drivers/gpu/amd/ellesmere/src/EllesmereTypes.cpp, userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereVbios.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereInitReq; }
    }

    verification def VerifyEllesmere002 {
        doc /* Parent trace for VICTORIOS-DRV-ELLESMERE-002 GPUVM and SMC requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-002";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp, userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereMm.hpp, userspace/drivers/gpu/amd/ellesmere/src/EllesmereMm.cpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereMmReq; }
    }

    verification def VerifyEllesmere003 {
        doc /* Parent trace for VICTORIOS-DRV-ELLESMERE-003 ring and reset requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-003";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRings.hpp, userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDriver.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereRingsReq; }
    }

    verification def VerifyEllesmere004 {
        doc /* Parent trace for VICTORIOS-DRV-ELLESMERE-004 display requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-004";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDisplay.hpp, userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDriver.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDisplayReq; }
    }

    verification def VerifyEllesmere005 {
        doc /* Parent trace for VICTORIOS-DRV-ELLESMERE-005 OpenCL bridge requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-005";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereOpenClBridge.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereOpenClReq; }
    }

    verification def VerifyEllesmere006 {
        doc /* Parent trace auditing Ring-3 capability-confined GPU mapping. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-006";
            subsystem = "ellesmere";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereRing3IsoReq; }
    }

    verification def TraceEll00101 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-001-01 to EllesmereTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-001-01";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-001";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereIdsLeaf; }
    }

    verification def TraceEll00102 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-001-02 to EllesmereTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-001-02";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-001";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmerePciOffsetsLeaf; }
    }

    verification def TraceEll00103 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-001-03 to EllesmereTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-001-03";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-001";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDeviceInfoLeaf; }
    }

    verification def TraceEll00104 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-001-04 to EllesmereTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-001-04";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-001";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/src/EllesmereTypes.cpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereBarImplLeaf; }
    }

    verification def TraceEll00105 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-001-05 to EllesmereVbios.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-001-05";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-001";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereVbios.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereVbiosLeaf; }
    }

    verification def TraceEll00106 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-001-06 to EllesmereVbios.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-001-06";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-001";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereVbios.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereGopLeaf; }
    }

    verification def TraceEll00201 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-002-01 to EllesmereTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-002-01";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-002";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereMmRegsLeaf; }
    }

    verification def TraceEll00202 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-002-02 to EllesmereMm.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-002-02";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-002";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereMm.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereGpuVmFlagsLeaf; }
    }

    verification def TraceEll00203 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-002-03 to EllesmereMm.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-002-03";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-002";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/src/EllesmereMm.cpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereMmImplLeaf; }
    }

    verification def TraceEll00204 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-002-04 to EllesmereMm.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-002-04";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-002";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereMm.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereSmcAccessLeaf; }
    }

    verification def TraceEll00301 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-003-01 to EllesmereRings.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-003-01";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-003";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRings.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmerePm4ConstLeaf; }
    }

    verification def TraceEll00302 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-003-02 to EllesmereRings.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-003-02";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-003";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRings.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereRingOpsLeaf; }
    }

    verification def TraceEll00303 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-003-03 to EllesmereDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-003-03";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-003";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDriver.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDriverProbeLeaf; }
    }

    verification def TraceEll00304 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-003-04 to EllesmereDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-003-04";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-003";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDriver.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDriverControlLeaf; }
    }

    verification def TraceEll00401 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-004-01 to EllesmereDisplay.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-004-01";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-004";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDisplay.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDceRegsLeaf; }
    }

    verification def TraceEll00402 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-004-02 to EllesmereDisplay.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-004-02";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-004";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDisplay.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDceOpsLeaf; }
    }

    verification def TraceEll00403 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-004-03 to EllesmereDisplay.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-004-03";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-004";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDisplay.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDceTimingRegsLeaf; }
    }

    verification def TraceEll00404 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-004-04 to EllesmereDisplay.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-004-04";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-004";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDisplay.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDcePipeProbeLeaf; }
    }

    verification def TraceEll00405 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-004-05 to EllesmereDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-004-05";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-004";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDriver.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereDriverDisplayLeaf; }
    }

    verification def TraceEll00501 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-005-01 to EllesmereOpenClBridge.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-005-01";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-005";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereOpenClBridge.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereOclTypesLeaf; }
    }

    verification def TraceEll00502 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-005-02 to EllesmereOpenClBridge.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-005-02";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-005";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereOpenClBridge.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereOclBridgeLeaf; }
    }

    verification def TraceEll00601 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-006-01 to EllesmereRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-006-01";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-006";
            subsystem = "ellesmere";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereCapSlotsLeaf; }
    }

    verification def TraceEll00602 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-006-02 to EllesmereRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-006-02";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-006";
            subsystem = "ellesmere";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereMapAdapterLeaf; }
    }

    verification def TraceEll00205 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-002-05 to EllesmereTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-002-05";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-002";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereTypes.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereHqdRegsLeaf; }
    }

    verification def TraceEll00305 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-003-05 to EllesmereRings.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-003-05";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-003";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRings.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereMecHwRingLeaf; }
    }

    verification def TraceEll00306 {
        doc /* Traces VICTORIOS-DRV-ELLESMERE-003-06 to EllesmereDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-ELLESMERE-003-06";
            parentRequirementId = "VICTORIOS-DRV-ELLESMERE-003";
            subsystem = "ellesmere";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereDriver.hpp";
            smtProof = "userspace/drivers/gpu/amd/ellesmere/verification/smt/ellesmere_proof.py";
            bmcProof = "userspace/drivers/gpu/amd/ellesmere/verification/bmc/ellesmere_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/amd/ellesmere/verification/tla/Ellesmere.tla";
            runtimeTest = "userspace/drivers/gpu/amd/ellesmere/tests/EllesmereTest.cpp";
        }
        objective { verify requirement req : EllesmereMecHwSubmitLeaf; }
    }
}
