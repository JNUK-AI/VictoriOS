package Gk107glStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/gpu/nvidia/gk107gl. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative GPU specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item NvidiaKeplerDocs : NormativeSpecification {
        doc /* NVIDIA Open GPU Documentation covering Kepler GK107 registers, MMU, PFIFO, and PDISP. */
        :>> identifier = "NVIDIA Open GPU Documentation";
        :>> title = "NVIDIA Kepler GK107 Architecture and Register Reference";
        :>> version = "GK107 / NVE7";
        :>> uri = "https://download.nvidia.com/open-gpu-doc/";
    }

    item PcieBaseSpec : NormativeSpecification {
        doc /* PCI Express Base Specification governing Type-0 configuration headers and BAR decoding. */
        :>> identifier = "PCI Express Base Specification";
        :>> title = "PCI Express Base Specification";
        :>> version = "Revision 3.0";
        :>> uri = "https://pcisig.com/specifications";
    }

    item KhronosOpenCl12 : NormativeSpecification {
        doc /* Khronos OpenCL 1.2 specification governing device topology and NDRange dispatch. */
        :>> identifier = "Khronos OpenCL Specification";
        :>> title = "The OpenCL Specification";
        :>> version = "Version 1.2";
        :>> uri = "https://registry.khronos.org/OpenCL/specs/opencl-1.2.pdf";
    }
}

package Gk107glTypes {
    doc /* Lifecycle and safety profile types for the NVIDIA GK107GL GRID K1 driver. */
    private import ScalarValues::*;

    enum def Gk107glLifecycleState {
        doc /* Lifecycle states for one NVIDIA GK107GL GPU instance. */
        enum uninitialized;
        enum init;
        enum ready;
        enum resetting;
        enum error;
    }

    attribute def Gk107glProfile {
        doc /* Runtime safety flags governing BAR decoding, VBIOS, MMU, channels, and OpenCL. */
        attribute lifecycle_state : Gk107glLifecycleState;
        attribute bar_valid : Boolean;
        attribute vbios_safe : Boolean;
        attribute gpuvm_disjoint : Boolean;
        attribute channels_bounded : Boolean;
        attribute display_safe : Boolean;
        attribute opencl_safe : Boolean;
        attribute cap_confined : Boolean;
    }
}

package Gk107glRequirements {
    doc /* Scoped requirements governing userspace/drivers/gpu/nvidia/gk107gl. */
    private import Gk107glTypes::*;
    private import Gk107glStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-GK107GL-001'> Gk107glInitReq {
        doc /* The driver shall validate PCI BARs, parse BIT VBIOS safely, and preserve GOP scanout. */
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PCI BAR and BIT VBIOS";
            normType = "shall";
        }
        subject profile : Gk107glProfile;
        require constraint {
            profile.bar_valid and profile.vbios_safe
        }
    }

    requirement def <'VICTORIOS-DRV-GK107GL-001-01'> Gk107glIdsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PCI Device IDs";
            normType = "shall";
        }
        doc /* The types header shall declare NVIDIA GK107GL device IDs and BAR sizes. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-001-02'> Gk107glPciOffsetsLeaf {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Revision 3.0";
            clause = "Type-0 Configuration Space";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and command masks. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-001-03'> Gk107glDeviceInfoLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PCI Aperture Metadata";
            normType = "shall";
        }
        doc /* The types header shall declare status codes and device aperture metadata. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-001-04'> Gk107glBarImplLeaf {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Revision 3.0";
            clause = "BAR Decoding";
            normType = "shall";
        }
        doc /* The types implementation shall validate GK107GL IDs, boot chip ID, and BARs. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-001-05'> Gk107glVbiosLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "BIT VBIOS ROM Header";
            normType = "shall";
        }
        doc /* The VBIOS header shall parse BIT VBIOS headers with full bounds checks. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-001-07'> Gk107glVbiosTokensLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "BIT VBIOS Token Table";
            normType = "shall";
        }
        doc /* The VBIOS header shall decode BIT token descriptors with bounds checks. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-001-06'> Gk107glGopLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "GOP Scanout Preservation";
            normType = "shall";
        }
        doc /* The VBIOS header shall validate GOP scanout regions inside BAR1. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002'> Gk107glMmReq {
        doc /* The driver shall isolate VRAM carve-outs, encode Kepler PTEs, and guard PRAMIN access. */
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "MMU, PRAMIN, and PTHERM Registers";
            normType = "shall";
        }
        subject profile : Gk107glProfile;
        require constraint {
            profile.gpuvm_disjoint and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-01'> Gk107glPmcRegsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PMC and PBUS Registers";
            normType = "shall";
        }
        doc /* The types header shall declare PMC, PBUS, and PRAMIN register offsets. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-02'> Gk107glPteFlagsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Kepler PTE Format";
            normType = "shall";
        }
        doc /* The memory header shall declare Kepler MMU page-table flag bits and masks. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-03'> Gk107glMmImplLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PTE Encoding and Carve-Out Allocation";
            normType = "shall";
        }
        doc /* The memory module shall encode PTEs, check MMIO bounds, and allocate carve-outs. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-04'> Gk107glPraminMmuLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PRAMIN Window and TLB Invalidation";
            normType = "shall";
        }
        doc /* The memory header shall guard PRAMIN window access and MMU TLB invalidation. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-05'> Gk107glPfifoRegsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PFIFO and USERD Registers";
            normType = "shall";
        }
        doc /* The types header shall declare PFIFO and USERD doorbell register offsets. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-06'> Gk107glPfbPthermRegsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PFB, PTIMER, and PTHERM Registers";
            normType = "shall";
        }
        doc /* The types header shall declare PFB, MMU, PTIMER, and PTHERM register offsets. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-07'> Gk107glPdeTypesLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Kepler PDE Format and PRAMIN Block Write";
            normType = "shall";
        }
        doc /* The memory header shall declare Kepler PDE types and a bounded PRAMIN dword writer. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-002-08'> Gk107glPdeImplLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Kepler PDE Encoding";
            normType = "shall";
        }
        doc /* The memory module shall encode and decode 40-bit Kepler PDE entries safely. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003'> Gk107glChannelReq {
        doc /* The driver shall frame GPFIFO methods, manage rings, emit semaphores, and reset engines. */
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PFIFO Pushbuffer and GPFIFO Submission";
            normType = "shall";
        }
        subject profile : Gk107glProfile;
        require constraint {
            profile.channels_bounded and profile.gpuvm_disjoint
        }
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-01'> Gk107glMethodConstLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Kepler Method Headers and Classes";
            normType = "shall";
        }
        doc /* The channels header shall declare Kepler class IDs, method masks, and ring bounds. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-02'> Gk107glPushRingOpsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "GPFIFO Entry and Pushbuffer Encoding";
            normType = "shall";
        }
        doc /* The channels header shall encode GPFIFO entries and append wrapped pushbuffer methods. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-03'> Gk107glDriverProbeLeaf {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Revision 3.0";
            clause = "Multi-Bus Device Discovery";
            normType = "shall";
        }
        doc /* The driver header shall probe up to four GK107GL GPUs across reachable buses. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-04'> Gk107glDriverControlLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Engine Lifecycle and PMC Reset";
            normType = "shall";
        }
        doc /* The driver header shall orchestrate init, telemetry, VRAM allocation, and PMC resets. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-05'> Gk107glHwChannelRingLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Hardware Channel DMA and Semaphores";
            normType = "shall";
        }
        doc /* The channels header shall bind hardware DMA rings and poll semaphore writebacks. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-06'> Gk107glHwChannelSubmitLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "USERD Doorbell Submission";
            normType = "shall";
        }
        doc /* The driver header shall configure compute channels, ring USERD, and wait for fences. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-07'> Gk107glFifoTypesLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "RAMIN, RAMFC, and Runlist Layouts";
            normType = "shall";
        }
        doc /* The FIFO header shall declare RAMIN, RAMFC, runlist, and channel setup types. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-003-08'> Gk107glFifoOpsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Channel Binding and PFIFO Runlist Commit";
            normType = "shall";
        }
        doc /* The FIFO header shall encode runlists, populate RAMIN, and commit PFIFO channels safely. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-004'> Gk107glDisplayReq {
        doc /* The driver shall configure PDISP head zero surfaces and export framebuffer geometry. */
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PDISP Head 0 Primary Surface";
            normType = "shall";
        }
        subject profile : Gk107glProfile;
        require constraint {
            profile.display_safe and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-GK107GL-004-01'> Gk107glPdispRegsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PDISP Surface Registers";
            normType = "shall";
        }
        doc /* The display header shall declare PDISP head zero register offsets and mode descriptors. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-004-02'> Gk107glPdispOpsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Mode Validation and Export";
            normType = "shall";
        }
        doc /* The display header shall programme head zero surfaces and export FramebufferSurface. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-005'> Gk107glOpenClReq {
        doc /* The driver shall expose an OpenCL topology and generation-tagged QMD dispatch bridge. */
        @NormativeRef {
            'standard' = "Khronos OpenCL Specification";
            volume = "Version 1.2";
            clause = "Device Topology and NDRange Dispatch";
            normType = "shall";
        }
        subject profile : Gk107glProfile;
        require constraint {
            profile.opencl_safe and profile.channels_bounded
        }
    }

    requirement def <'VICTORIOS-DRV-GK107GL-005-01'> Gk107glOclTypesLeaf {
        @NormativeRef {
            'standard' = "Khronos OpenCL Specification";
            volume = "Version 1.2";
            clause = "NVIDIA Device Topology";
            normType = "shall";
        }
        doc /* The OpenCL bridge header shall define the 16-byte NVIDIA topology and dispatch types. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-005-02'> Gk107glOclBridgeLeaf {
        @NormativeRef {
            'standard' = "Khronos OpenCL Specification";
            volume = "Version 1.2";
            clause = "NDRange Kernel Dispatch";
            normType = "shall";
        }
        doc /* The OpenCL bridge header shall validate handles and lower dispatches into QMD methods. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-006'> Gk107glRing3IsoReq {
        doc /* The Ring-3 adapter shall map GPU BARs solely via kernel capabilities. */
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Capability Isolation";
            normType = "shall";
        }
        subject profile : Gk107glProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-GK107GL-006-01'> Gk107glCapSlotsLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Capability Slot Layout";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall declare fixed capability slots for GPU apertures. */
    }

    requirement def <'VICTORIOS-DRV-GK107GL-006-02'> Gk107glMapAdapterLeaf {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "Capability Mapping";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall map device apertures and query physical VRAM addresses safely. */
    }

    dependency gk107gl_001_std from Gk107glInitReq to NvidiaKeplerDocs;
    dependency gk107gl_001_pci from Gk107glInitReq to PcieBaseSpec;
    dependency gk107gl_002_std from Gk107glMmReq to NvidiaKeplerDocs;
    dependency gk107gl_003_std from Gk107glChannelReq to NvidiaKeplerDocs;
    dependency gk107gl_004_std from Gk107glDisplayReq to NvidiaKeplerDocs;
    dependency gk107gl_005_std from Gk107glOpenClReq to KhronosOpenCl12;
    dependency gk107gl_006_std from Gk107glRing3IsoReq to NvidiaKeplerDocs;
}

package Gk107glBlocks {
    doc /* Structural contract for the freestanding NVIDIA GK107GL GRID K1 GPU driver. */
    private import Gk107glTypes::*;
    private import Gk107glRequirements::*;

    part def Gk107glController {
        doc /* Freestanding Ring-3 NVIDIA GK107GL GPU driver covering init through OpenCL. */
        attribute profile : Gk107glProfile;
        assert satisfy requirement req001 : Gk107glInitReq by profile;
        assert satisfy requirement req002 : Gk107glMmReq by profile;
        assert satisfy requirement req003 : Gk107glChannelReq by profile;
        assert satisfy requirement req004 : Gk107glDisplayReq by profile;
        assert satisfy requirement req005 : Gk107glOpenClReq by profile;
        assert satisfy requirement req006 : Gk107glRing3IsoReq by profile;
    }
}

package Gk107glVerification {
    doc /* Verification trace records for userspace/drivers/gpu/nvidia/gk107gl requirements. */
    private import Gk107glRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyGk107gl001 {
        doc /* Parent trace for VICTORIOS-DRV-GK107GL-001 init requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp, userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glTypes.cpp, userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glVbios.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glInitReq; }
    }

    verification def VerifyGk107gl002 {
        doc /* Parent trace for VICTORIOS-DRV-GK107GL-002 MMU and PRAMIN requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp, userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glMm.hpp, userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glMm.cpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glMmReq; }
    }

    verification def VerifyGk107gl003 {
        doc /* Parent trace for VICTORIOS-DRV-GK107GL-003 channel and reset requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glChannels.hpp, userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glFifo.hpp, userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDriver.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glChannelReq; }
    }

    verification def VerifyGk107gl004 {
        doc /* Parent trace for VICTORIOS-DRV-GK107GL-004 display requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-004";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDisplay.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glDisplayReq; }
    }

    verification def VerifyGk107gl005 {
        doc /* Parent trace for VICTORIOS-DRV-GK107GL-005 OpenCL bridge requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-005";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glOpenClBridge.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glOpenClReq; }
    }

    verification def VerifyGk107gl006 {
        doc /* Parent trace auditing Ring-3 capability-confined GPU mapping. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-006";
            subsystem = "gk107gl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glRing3IsoReq; }
    }

    verification def TraceGk00101 {
        doc /* Traces VICTORIOS-DRV-GK107GL-001-01 to Gk107glTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001-01";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glIdsLeaf; }
    }

    verification def TraceGk00102 {
        doc /* Traces VICTORIOS-DRV-GK107GL-001-02 to Gk107glTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001-02";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPciOffsetsLeaf; }
    }

    verification def TraceGk00103 {
        doc /* Traces VICTORIOS-DRV-GK107GL-001-03 to Gk107glTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001-03";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glDeviceInfoLeaf; }
    }

    verification def TraceGk00104 {
        doc /* Traces VICTORIOS-DRV-GK107GL-001-04 to Gk107glTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001-04";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glTypes.cpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glBarImplLeaf; }
    }

    verification def TraceGk00105 {
        doc /* Traces VICTORIOS-DRV-GK107GL-001-05 to Gk107glVbios.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001-05";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glVbios.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glVbiosLeaf; }
    }

    verification def TraceGk00107 {
        doc /* Traces VICTORIOS-DRV-GK107GL-001-07 to Gk107glVbios.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001-07";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glVbios.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glVbiosTokensLeaf; }
    }

    verification def TraceGk00106 {
        doc /* Traces VICTORIOS-DRV-GK107GL-001-06 to Gk107glVbios.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-001-06";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-001";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glVbios.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glGopLeaf; }
    }

    verification def TraceGk00201 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-01 to Gk107glTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-01";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPmcRegsLeaf; }
    }

    verification def TraceGk00202 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-02 to Gk107glMm.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-02";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glMm.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPteFlagsLeaf; }
    }

    verification def TraceGk00203 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-03 to Gk107glMm.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-03";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glMm.cpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glMmImplLeaf; }
    }

    verification def TraceGk00204 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-04 to Gk107glMm.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-04";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glMm.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPraminMmuLeaf; }
    }

    verification def TraceGk00205 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-05 to Gk107glTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-05";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPfifoRegsLeaf; }
    }

    verification def TraceGk00206 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-06 to Gk107glTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-06";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glTypes.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPfbPthermRegsLeaf; }
    }

    verification def TraceGk00207 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-07 to Gk107glMm.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-07";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glMm.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPdeTypesLeaf; }
    }

    verification def TraceGk00208 {
        doc /* Traces VICTORIOS-DRV-GK107GL-002-08 to Gk107glMm.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-002-08";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-002";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glMm.cpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPdeImplLeaf; }
    }

    verification def TraceGk00301 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-01 to Gk107glChannels.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-01";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glChannels.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glMethodConstLeaf; }
    }

    verification def TraceGk00302 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-02 to Gk107glChannels.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-02";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glChannels.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPushRingOpsLeaf; }
    }

    verification def TraceGk00303 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-03 to Gk107glDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-03";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDriver.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glDriverProbeLeaf; }
    }

    verification def TraceGk00304 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-04 to Gk107glDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-04";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDriver.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glDriverControlLeaf; }
    }

    verification def TraceGk00305 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-05 to Gk107glChannels.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-05";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glChannels.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glHwChannelRingLeaf; }
    }

    verification def TraceGk00306 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-06 to Gk107glDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-06";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDriver.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glHwChannelSubmitLeaf; }
    }

    verification def TraceGk00307 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-07 to Gk107glFifo.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-07";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glFifo.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glFifoTypesLeaf; }
    }

    verification def TraceGk00308 {
        doc /* Traces VICTORIOS-DRV-GK107GL-003-08 to Gk107glFifo.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-003-08";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-003";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glFifo.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glFifoOpsLeaf; }
    }

    verification def TraceGk00401 {
        doc /* Traces VICTORIOS-DRV-GK107GL-004-01 to Gk107glDisplay.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-004-01";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-004";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDisplay.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPdispRegsLeaf; }
    }

    verification def TraceGk00402 {
        doc /* Traces VICTORIOS-DRV-GK107GL-004-02 to Gk107glDisplay.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-004-02";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-004";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glDisplay.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glPdispOpsLeaf; }
    }

    verification def TraceGk00501 {
        doc /* Traces VICTORIOS-DRV-GK107GL-005-01 to Gk107glOpenClBridge.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-005-01";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-005";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glOpenClBridge.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glOclTypesLeaf; }
    }

    verification def TraceGk00502 {
        doc /* Traces VICTORIOS-DRV-GK107GL-005-02 to Gk107glOpenClBridge.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-005-02";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-005";
            subsystem = "gk107gl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glOpenClBridge.hpp";
            smtProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/smt/gk107gl_proof.py";
            bmcProof = "userspace/drivers/gpu/nvidia/gk107gl/verification/bmc/gk107gl_bmc.cpp";
            tlaModel = "userspace/drivers/gpu/nvidia/gk107gl/verification/tla/Gk107gl.tla";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glOclBridgeLeaf; }
    }

    verification def TraceGk00601 {
        doc /* Traces VICTORIOS-DRV-GK107GL-006-01 to Gk107glRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-006-01";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-006";
            subsystem = "gk107gl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glCapSlotsLeaf; }
    }

    verification def TraceGk00602 {
        doc /* Traces VICTORIOS-DRV-GK107GL-006-02 to Gk107glRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-GK107GL-006-02";
            parentRequirementId = "VICTORIOS-DRV-GK107GL-006";
            subsystem = "gk107gl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/gpu/nvidia/gk107gl/tests/Gk107glTest.cpp";
        }
        objective { verify requirement req : Gk107glMapAdapterLeaf; }
    }
}
