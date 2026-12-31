package OpenCLStandards {
    doc /* Standalone normative standards catalog for the reusable dlopen OpenCL 1.2/3.0 backend.
           Scoped strictly to Herald requirements REQ-007, REQ-008, REQ-009, REQ-010, and REQ-011. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/opencl. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item Khronos_OpenCL_Spec : NormativeSpecification {
        doc /* Khronos OpenCL 1.2 / 3.0 compute API and C99 kernel language specification. */
        :>> identifier = "OpenCL 1.2 / 3.0";
        :>> title = "Khronos OpenCL 1.2 / 3.0 Specification";
        :>> version = "1.2 / 3.0";
        :>> uri = "https://registry.khronos.org/OpenCL/";
    }

    item POSIX_2024_Dlopen : NormativeSpecification {
        doc /* IEEE Std 1003.1-2024 (POSIX.1-2024) dynamic loading interface (dlopen, dlsym, dlclose). */
        :>> identifier = "POSIX.1-2024";
        :>> title = "IEEE Std 1003.1-2024 (POSIX.1-2024) Dynamic Linking";
        :>> version = "2024";
        :>> uri = "https://pubs.opengroup.org/onlinepubs/9799919799/";
    }

    item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }

    item AMD_RDNA4_ISA : NormativeSpecification {
        doc /* AMD RDNA 4 (gfx1200) Instruction Set Architecture Reference Guide governing Wave32 kernel overrides. */
        :>> identifier = "AMD RDNA4 ISA";
        :>> title = "AMD RDNA4 Instruction Set Architecture Reference Guide";
        :>> version = "gfx1200";
        :>> uri = "https://gpuopen.com/amd-gpu-architecture-programming-documentation/";
    }
}

package OpenCLTypes {
    doc /* Value types and enumerations for the standalone OpenCL backend (REQ-008, REQ-009, REQ-010, REQ-011). */
    private import ScalarValues::*;

    enum def RuntimePhase {
        doc /* Monotonic lifecycle states of the dynamic OpenCL runtime handle. */
        enum unloaded;
        enum loaded;
        enum ready;
        enum closed;
    }

    item def OpenCLRuntimeArtifact {
        doc /* Loading, SDK-independence, multi-device enumeration, VRAM query, and cleanup properties of the dlopen OpenCL runtime. */
        attribute uses_dlopen : Boolean;
        attribute requires_link_time_sdk : Boolean;
        attribute releases_all_handles_on_close : Boolean;
        attribute supports_multi_device_enumeration : Boolean;
        attribute queries_device_global_mem_size : Boolean;
    }

    attribute def KernelParityProfile {
        doc /* Portability, generic/hardware separation, and CPU-oracle parity profile for the embedded OpenCL 1.2 kernels (generic/, qwen/qwen35/, and amd/gfx1200/ overrides). */
        attribute uses_opencl12_core_only : Boolean;
        attribute covers_all_hal_ops : Boolean;
        attribute matches_cpu_oracle : Boolean;
        attribute separates_generic_and_hw_kernels : Boolean;
        attribute supports_moe_and_hc_ops : Boolean;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/opencl. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }
}

package OpenCLRequirements {
    doc /* Scoped requirements for userspace/libs/opencl derived from Herald REQ-007, REQ-008, REQ-009, REQ-010, and REQ-011. */
    private import OpenCLTypes::*;
    private import OpenCLStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'OCL-001'> DynamicLoaderRequirement {
        doc /* The accelerator loader shall resolve runtime symbols dynamically without vendor software kits. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "System Interfaces";
            clause = "dlopen, dlsym, dlclose";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "OpenCL 1.2 / 3.0";
            volume = "Specification";
            clause = "ICD Loader ABI (libOpenCL.so.1 / libOpenCL.so), clGetDeviceIDs, CL_DEVICE_GLOBAL_MEM_SIZE, and CL_DEVICE_TOPOLOGY_AMD";
            normType = "shall";
        }
        subject runtime : OpenCLRuntimeArtifact;
        require constraint {
            runtime.uses_dlopen
            and not runtime.requires_link_time_sdk
            and runtime.supports_multi_device_enumeration
            and runtime.queries_device_global_mem_size
        }
    }

    requirement def <'OCL-002'> OpenCL12KernelPortabilityRequirement {
        doc /* Portable accelerator kernels shall use strictly portable core features and match reference results. */
        @NormativeRef {
            'standard' = "OpenCL 1.2 / 3.0";
            volume = "Specification";
            clause = "OpenCL C 1.2 kernel language";
            normType = "shall";
        }
        subject parity : KernelParityProfile;
        require constraint {
            parity.uses_opencl12_core_only
            and parity.covers_all_hal_ops
            and parity.supports_moe_and_hc_ops
            and parity.matches_cpu_oracle
        }
    }

    requirement def <'OCL-003'> DeviceResourceSafetyRequirement {
        doc /* The accelerator backend shall release every buffer, event, queue, and kernel handle. */
        @NormativeRef {
            'standard' = "OpenCL 1.2 / 3.0";
            volume = "Specification";
            clause = "Object lifetime and reference counting";
            normType = "shall";
        }
        subject runtime : OpenCLRuntimeArtifact;
        require constraint {
            runtime.releases_all_handles_on_close
        }
    }

    requirement def <'OCL-004'> StdlibOnlyIsolationRequirement {
        doc /* The accelerator library shall use only C++23, sibling compute, and dynamic loading. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "C++23 language, standard library, and header isolation";
            normType = "shall";
        }
        subject impl : LibraryImplementationProfile;
        require constraint {
            impl.language_standard == "ISO/IEC 14882:2024"
            and impl.third_party_dep_count == 0
            and not impl.has_herald_back_deps
        }
    }

    requirement def <'OCL-005'> HardwareModelKernelHierarchyRequirement {
        doc /* The accelerator library shall separate portable kernels from hardware-specific kernel files. */
        @NormativeRef {
            'standard' = "OpenCL 1.2 / 3.0";
            volume = "Specification";
            clause = "CL_DEVICE_VENDOR and CL_DEVICE_NAME device identification";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "AMD RDNA4 ISA";
            volume = "ISA Reference";
            clause = "Wave32 gfx1200 kernel overrides, cl_khr_fp16, and 16x16x16 WMMA prefill GEMMs";
            normType = "shall";
        }
        subject parity : KernelParityProfile;
        require constraint {
            parity.separates_generic_and_hw_kernels and parity.matches_cpu_oracle
        }
    }

    dependency ocl001_standards from DynamicLoaderRequirement to POSIX_2024_Dlopen, Khronos_OpenCL_Spec;
    dependency ocl002_standards from OpenCL12KernelPortabilityRequirement to Khronos_OpenCL_Spec;
    dependency ocl003_standards from DeviceResourceSafetyRequirement to Khronos_OpenCL_Spec;
    dependency ocl004_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;
    dependency ocl005_standards from HardwareModelKernelHierarchyRequirement to Khronos_OpenCL_Spec, AMD_RDNA4_ISA;


    requirement def <'OCL-001-01'> DynamicLoaderRequirementLoaderHdr {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "ICD Dispatch";
            normType = "shall";
        }
        doc /* The OpenCL loader header shall declare runtime symbol table structures. */
    }

    requirement def <'OCL-001-02'> DynamicLoaderRequirementLoaderImpl {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "ICD Dispatch";
            normType = "shall";
        }
        doc /* The OpenCL loader implementation shall resolve ICD symbols via dynamic loading. */
    }

    requirement def <'OCL-002-01'> OpenCL12KernelPortabilityRequirementKernelsHdr {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "OpenCL C Kernels";
            normType = "shall";
        }
        doc /* The kernels header shall declare embedded OpenCL C source accessors. */
    }

    requirement def <'OCL-002-02'> OpenCL12KernelPortabilityRequirementKernelsImpl {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "OpenCL C Kernels";
            normType = "shall";
        }
        doc /* The kernels implementation shall register OpenCL C program sources for compilation. */
    }

    requirement def <'OCL-002-03'> OpenCL12KernelPortabilityRequirementCommonCl {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Common Macros";
            normType = "shall";
        }
        doc /* The common OpenCL source shall define shared GPU kernel helpers. */
    }

    requirement def <'OCL-002-04'> OpenCL12KernelPortabilityRequirementCoreCl {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Core Kernels";
            normType = "shall";
        }
        doc /* The core OpenCL source shall implement GPU normalisation and activation kernels. */
    }

    requirement def <'OCL-002-05'> OpenCL12KernelPortabilityRequirementQuantCl {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Quantised Kernels";
            normType = "shall";
        }
        doc /* The quantised OpenCL source shall implement GPU quantised matvec kernels. */
    }

    requirement def <'OCL-002-06'> OpenCL12KernelPortabilityRequirementQwen35Cl {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Qwen3.5 Kernels";
            normType = "shall";
        }
        doc /* The Qwen3.5 OpenCL source shall implement GPU hybrid attention kernels. */
    }

    requirement def <'OCL-003-01'> DeviceResourceSafetyRequirementBackendHdr {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Resource Safety";
            normType = "shall";
        }
        doc /* The OpenCL backend header shall declare RAII device buffer and context interfaces. */
    }

    requirement def <'OCL-003-02'> DeviceResourceSafetyRequirementInternalHdr {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Internal Validation";
            normType = "shall";
        }
        doc /* The internal OpenCL header shall define work-size rounding and buffer validation helpers. */
    }

    requirement def <'OCL-003-03'> DeviceResourceSafetyRequirementBackendImpl {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Lifecycle Wrappers";
            normType = "shall";
        }
        doc /* The backend implementation shall manage device contexts, queues, and buffer lifetimes. */
    }

    requirement def <'OCL-003-04'> DeviceResourceSafetyRequirementBackendKernels {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Program Cache";
            normType = "shall";
        }
        doc /* The kernel cache unit shall compile programs and retain kernel handles safely. */
    }

    requirement def <'OCL-003-05'> DeviceResourceSafetyRequirementBackendAttention {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Attention Dispatch";
            normType = "shall";
        }
        doc /* The attention wrapper shall dispatch OpenCL attention kernels with validated bounds. */
    }

    requirement def <'OCL-003-06'> DeviceResourceSafetyRequirementBackendMatMul {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "MatMul Dispatch";
            normType = "shall";
        }
        doc /* The matrix multiplication wrapper shall validate every buffer extent before dispatch. */
    }

    requirement def <'OCL-003-07'> DeviceResourceSafetyRequirementBackendMoe {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "MoE Dispatch";
            normType = "shall";
        }
        doc /* The MoE wrapper shall dispatch OpenCL sparse expert kernels safely. */
    }

    requirement def <'OCL-003-08'> DeviceResourceSafetyRequirementBackendOps {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Elementwise Dispatch";
            normType = "shall";
        }
        doc /* The ops wrapper shall dispatch OpenCL elementwise and norm kernels safely. */
    }

    requirement def <'OCL-003-09'> DeviceResourceSafetyRequirementBackendQwen35 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Qwen3.5 Dispatch";
            normType = "shall";
        }
        doc /* The Qwen3.5 wrapper shall dispatch OpenCL hybrid operator kernels safely. */
    }

    requirement def <'OCL-003-10'> DeviceResourceSafetyRequirementDeviceTypesHdr {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Device Descriptors";
            normType = "shall";
        }
        doc /* The OpenCL types header shall encapsulate device handles, pinned staging buffers, and compiled kernel descriptors. */
    }

    requirement def <'OCL-003-11'> DeviceResourceSafetyRequirementTransfer {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Buffer Transfers";
            normType = "shall";
        }
        doc /* The OpenCL transfer unit shall bound pinned staging windows and release event handles after copies. */
    }

    requirement def <'OCL-003-12'> DeviceResourceSafetyRequirementAttentionBatch {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Batched Attention Dispatch";
            normType = "shall";
        }
        doc /* The OpenCL batched-attention unit shall validate head dimensions and dispatch `Wave32` or generic attention kernels. */
    }

    requirement def <'OCL-003-13'> DeviceResourceSafetyRequirementNormRope {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Spec";
            clause = "Normalisation Dispatch";
            normType = "shall";
        }
        doc /* The OpenCL normalisation unit shall validate tensor strides before dispatching `RMSNorm`, `RoPE`, and activation kernels. */
    }


    requirement def <'OCL-005-01'> RDNA4OCL005Leaf01 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-01";
            normType = "shall";
        }
        doc /* The RDNA4 matrix-vector kernel shall preserve lane accumulation and reduction order for independent waves, including four-lane scale sharing. */
    }

    requirement def <'OCL-005-02'> RDNA4OCL005Leaf02 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-02";
            normType = "shall";
        }
        doc /* The RDNA4 group 02 kernels shall process dense attention positions in sequence order. */
    }

    requirement def <'OCL-005-03'> RDNA4OCL005Leaf03 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-03";
            normType = "shall";
        }
        doc /* The RDNA4 router shall store each selected expert and its normalised weight once in rank order with the original tie rule. */
    }

    requirement def <'OCL-005-04'> RDNA4OCL005Leaf04 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-04";
            normType = "shall";
        }
        doc /* The RDNA4 group 04 kernels shall preserve each quantised dot product's weight values and contribution order during packed extraction. */
    }

    requirement def <'OCL-005-05'> RDNA4OCL005Leaf05 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-05";
            normType = "shall";
        }
        doc /* The RDNA4 module in opencl shall implement assigned library symbols for group 05. */
    }

    requirement def <'OCL-005-06'> RDNA4OCL005Leaf06 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-06";
            normType = "shall";
        }
        doc /* The RDNA4 down projection shall reconstruct each five-bit weight in its original byte position before conversion to floating point. */
    }

    requirement def <'OCL-005-07'> RDNA4OCL005Leaf07 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-07";
            normType = "shall";
        }
        doc /* The RDNA4 group 07 kernels shall process sparse attention positions in selection order. */
    }

    requirement def <'OCL-005-08'> RDNA4OCL005Leaf08 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-08";
            normType = "shall";
        }
        doc /* The RDNA4 module in opencl shall implement assigned library symbols for group 08. */
    }

    requirement def <'OCL-005-09'> RDNA4OCL005Leaf09 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-09";
            normType = "shall";
        }
        doc /* The RDNA4 module in opencl shall implement assigned library symbols for group 09. */
    }

    requirement def <'OCL-005-10'> RDNA4OCL005Leaf10 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-10";
            normType = "shall";
        }
        doc /* The RDNA4 group 10 kernels shall preserve the requested cache format during attention loads. */
    }

    requirement def <'OCL-005-11'> RDNA4OCL005Leaf11 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-11";
            normType = "shall";
        }
        doc /* The RDNA4 hyper-connection and fused Q4_K and Q5_K expert reductions shall preserve the ordered floating point addition tree for lane zero. */
    }

    requirement def <'OCL-005-12'> RDNA4OCL005Leaf12 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-12";
            normType = "shall";
        }
        doc /* The RDNA4 packed weight helper shall combine four low nibbles with their corresponding fifth bits in increasing byte order. */
    }

    requirement def <'OCL-005-13'> RDNA4OCL005Leaf13 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-13";
            normType = "shall";
        }
        doc /* The RDNA4 output and vocabulary projections shall share paired scales within each lane quartet while preserving ordered products, sums and buffer bounds. */
    }

    requirement def <'OCL-005-14'> RDNA4OCL005Leaf14 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-14";
            normType = "shall";
        }
        doc /* The RDNA4 sparse attention reduction shall preserve the ordered score additions in every wave lane. */
    }

    requirement def <'OCL-005-15'> RDNA4OCL005Leaf15 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-005-15";
            normType = "shall";
        }
        doc /* The RDNA4 pool selector shall emit the highest scoring pools in position order with earlier positions winning ties. */
    }

    requirement def <'OCL-005-16'> RDNA4OCL005Leaf16 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.12.7";
            normType = "shall";
        }
        doc /* The Q8_0 accumulator shall preserve sixteen ordered block products per item across paired four-scale groups at both block strides. */
    }

    requirement def <'OCL-005-17'> RDNA4OCL005Leaf17 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.3";
            normType = "shall";
        }
        doc /* The RDNA4 expert decoder shall recover both six-bit scales and both minima from each Q4_K or Q5_K chunk in sub-block order. */
    }

    requirement def <'OCL-005-18'> RDNA4OCL005Leaf18 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.12.7";
            normType = "shall";
        }
        doc /* Each four-lane group shall preserve both ordered Q8_0 block scales per stream during the four-stream hyper-connection up projection. */
    }

    requirement def <'OCL-005-19'> RDNA4OCL005Leaf19 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.3";
            normType = "shall";
        }
        doc /* The fused IQ4_XS expert projection shall decode each nibble to its original signed table value in byte order. */
    }

    requirement def <'OCL-005-20'> RDNA4OCL005Leaf20 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.12.5";
            normType = "shall";
        }
        doc /* The 256-row FP32 router shall preserve sixteen ordered four-element products per lane for 2048 input columns. */
    }

    requirement def <'OCL-005-21'> RDNA4OCL005Leaf21 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.12.8";
            normType = "shall";
        }
        doc /* The 128-wide DeltaNet decode step shall pair two ordered 64-row sums per column within one wave after one workgroup barrier. */
    }

    requirement def <'OCL-005-22'> RDNA4OCL005Leaf22 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.12.2";
            normType = "shall";
        }
        doc /* The 128-wide DeltaNet preparation kernel shall preserve the ordered 64-item norm reduction within one wave. */
    }

    requirement def <'OCL-005-23'> RDNA4OCL005Leaf23 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.12.7";
            normType = "shall";
        }
        doc /* The 128-wide contiguous recurrent gate shall reuse each activation vector after the ordered wave reduction for in-place and separate outputs. */
    }

    requirement def <'OCL-005-24'> RDNA4OCL005Leaf24 {
        @NormativeRef {
            'standard' = "AMD RDNA4 ISA";
            volume = "Vector ALU";
            clause = "Data Parallel Primitives";
            normType = "shall";
        }
        doc /* The 512-column Q5_K expert down projection shall preserve each ordered 16-lane sum in its first lane for every valid output row. */
    }

    requirement def <'OCL-005-25'> RDNA4OCL005Leaf25 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "OpenCL C";
            clause = "Vector Data Load and Store Functions and Synchronization Functions";
            normType = "shall";
        }
        doc /* The gfx1200 Q8_0 prefill kernel shall preserve each ordered eight-element fragment across local memory transfers, including zero padding at tile edges. */
    }

    requirement def <'OCL-005-26'> RDNA4OCL005Leaf26 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "OpenCL C";
            clause = "Vector Data Load and Store Functions";
            normType = "shall";
        }
        doc /* The gfx1200 sparse prefill kernel shall preserve each query head's ordered Q4_0 key and value fragments within the selected token count. */
    }

    requirement def <'OCL-002-07'> CommonOCL002Leaf07 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-07";
            normType = "shall";
        }
        doc /* The Common module in opencl shall implement assigned library symbols for group 07. */
    }

    requirement def <'OCL-002-08'> CoreOCL002Leaf08 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-08";
            normType = "shall";
        }
        doc /* The Core module in opencl shall implement assigned library symbols for group 08. */
    }

    requirement def <'OCL-002-09'> CoreOCL002Leaf09 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-09";
            normType = "shall";
        }
        doc /* The Core module in opencl shall implement assigned library symbols for group 09. */
    }

    requirement def <'OCL-002-10'> CoreOCL002Leaf10 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-10";
            normType = "shall";
        }
        doc /* The Core module in opencl shall implement assigned library symbols for group 10. */
    }

    requirement def <'OCL-002-11'> CoreOCL002Leaf11 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-11";
            normType = "shall";
        }
        doc /* The Core module in opencl shall implement assigned library symbols for group 11. */
    }

    requirement def <'OCL-002-18'> SingleKeyOCL002Leaf18 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "Work-items";
            normType = "shall";
        }
        doc /* The pooling kernel shall store the current raw key in its ring slot when single-token fusion is active. */
    }

    requirement def <'OCL-002-19'> FourTapOCL002Leaf19 {
        @NormativeRef {
            'standard' = "OpenCL 1.2";
            volume = "Khronos Standard";
            clause = "6.12.7";
            normType = "shall";
        }
        doc /* The four-tap decode convolution shall reuse each packed history triple for the ordered products and the subsequent channel update. */
    }

    requirement def <'OCL-002-12'> QuantOCL002Leaf12 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-12";
            normType = "shall";
        }
        doc /* The Quant module in opencl shall implement assigned library symbols for group 12. */
    }

    requirement def <'OCL-002-13'> QuantOCL002Leaf13 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-13";
            normType = "shall";
        }
        doc /* The Quant module in opencl shall implement assigned library symbols for group 13. */
    }

    requirement def <'OCL-002-14'> QuantOCL002Leaf14 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-14";
            normType = "shall";
        }
        doc /* The Quant module in opencl shall implement assigned library symbols for group 14. */
    }

    requirement def <'OCL-002-15'> QuantOCL002Leaf15 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-15";
            normType = "shall";
        }
        doc /* The Quant module in opencl shall implement assigned library symbols for group 15. */
    }

    requirement def <'OCL-002-16'> Qwen35OCL002Leaf16 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-16";
            normType = "shall";
        }
        doc /* The Qwen35 module in opencl shall implement assigned library symbols for group 16. */
    }

    requirement def <'OCL-002-17'> Qwen35OCL002Leaf17 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-002-17";
            normType = "shall";
        }
        doc /* The Qwen35 module in opencl shall implement assigned library symbols for group 17. */
    }

    requirement def <'OCL-003-14'> OpenCLBackendOCL003Leaf14 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-14";
            normType = "shall";
        }
        doc /* The OpenCLBackend module in opencl shall implement assigned library symbols for group 14. */
    }

    requirement def <'OCL-003-15'> OpenCLBackendAttentionOCL003Leaf15 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-15";
            normType = "shall";
        }
        doc /* The OpenCLBackendAttention module in opencl shall implement assigned library symbols for group 15. */
    }

    requirement def <'OCL-003-16'> OpenCLBackendAttentionBatchOCL003Leaf16 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-16";
            normType = "shall";
        }
        doc /* The sparse attention dispatcher shall map each query head to one wave per split within the partial buffer bounds. */
    }

    requirement def <'OCL-003-28'> ScoreScratchOCL003Leaf28 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "clCreateBuffer";
            normType = "shall";
        }
        doc /* The backend shall bound sparse score buffer growth by the next representable power of two covering the required bytes. */
    }

    requirement def <'OCL-003-29'> ScoreLifetimeOCL003Leaf29 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "clReleaseMemObject";
            normType = "shall";
        }
        doc /* The backend shall release obsolete sparse score storage before replacement and retain an empty slot on allocation failure. */
    }

    requirement def <'OCL-003-17'> OpenCLBackendMatMulOCL003Leaf17 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-17";
            normType = "shall";
        }
        doc /* The OpenCLBackendMatMul module in opencl shall implement assigned library symbols for group 17. */
    }

    requirement def <'OCL-003-23'> OpenCLBackendMatMulOCL003Leaf23 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-23";
            normType = "shall";
        }
        doc /* The gfx1200 wrapper shall specialise only 2048 × 4096 and 2048-column projections with 8192, 12288, 99328, 124160 or 148992 rows. */
    }

    requirement def <'OCL-003-24'> OpenCLDecodeBindingsOCL003Leaf24 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "clSetKernelArg";
            normType = "shall";
        }
        doc /* The backend shall reuse only identical arguments from successful bindings to the same kernel within the current buffer lifetime. */
    }

    requirement def <'OCL-003-25'> SingleKeyOCL003Leaf25 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "clEnqueueCopyBuffer";
            normType = "shall";
        }
        doc /* The backend shall submit one ordered command for each single raw key with a distinct ring buffer. */
    }

    requirement def <'OCL-003-26'> StagedUploadOCLLeaf003Leaf26 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "clEnqueueWriteBuffer";
            normType = "shall";
        }
        doc /* The backend shall protect each staged upload range until the last ordered write completes. */
    }

    requirement def <'OCL-003-27'> DeltaPrepareOCLLeaf003Leaf27 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "clEnqueueNDRangeKernel";
            normType = "shall";
        }
        doc /* The backend shall select single-wave DeltaNet preparation only for validated 128-wide decode inputs with the specialised kernel. */
    }

    requirement def <'OCL-003-18'> OpenCLBackendMoeOCL003Leaf18 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-18";
            normType = "shall";
        }
        doc /* The OpenCLBackendMoe module in opencl shall implement assigned library symbols for group 18. */
    }

    requirement def <'OCL-003-30'> OpenCLBackendMoeOCL003Leaf30 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-30";
            normType = "shall";
        }
        doc /* The OpenCLBackendMoe module in opencl shall implement assigned library symbols for group 30. */
    }

    requirement def <'OCL-003-19'> OpenCLBackendOpsOCL003Leaf19 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-19";
            normType = "shall";
        }
        doc /* The OpenCLBackendOps module in opencl shall implement assigned library symbols for group 19. */
    }

    requirement def <'OCL-003-20'> OpenCLBackendQwen35OCL003Leaf20 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-20";
            normType = "shall";
        }
        doc /* The OpenCLBackendQwen35 module in opencl shall implement assigned library symbols for group 20. */
    }

    requirement def <'OCL-003-21'> OpenCLBackendInternalOCL003Leaf21 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-21";
            normType = "shall";
        }
        doc /* The OpenCLBackendInternal header in opencl shall provide overflow-checked float byte sizing helpers. */
    }

    requirement def <'OCL-003-22'> OpenCLBackendInternalOCL003Leaf22 {
        @NormativeRef {
            'standard' = "OpenCL 3.0";
            volume = "Khronos Standard";
            clause = "OCL-003-22";
            normType = "shall";
        }
        doc /* The OpenCLBackendInternal header in opencl shall provide buffer binding and kernel argument helpers. */
    }

    requirement def <'OCL-002-20'> SmallBlockGenericMoeKernels {
        @NormativeRef {
            'standard' = "OpenCL 1.2 / 3.0";
            volume = "Khronos Standard";
            clause = "Compact-tile MoE matvec kernels (IQ4_NL 32-elem and Q2_0 64-elem)";
            normType = "shall";
        }
        doc /* Portable OpenCL kernels shall execute small-block expert projections for IQ4_NL and Q2_0 weights. */
    }

    requirement def <'OCL-005-27'> SmallBlockRdna4MoeKernels {
        @NormativeRef {
            'standard' = "AMD RDNA4 ISA";
            volume = "ISA Reference";
            clause = "Wave32 compact-tile MoE matvec, tiered, CSR-dedup, and WMMA kernels";
            normType = "shall";
        }
        doc /* RDNA4 OpenCL kernels shall execute small-block expert projections across Wave32, CSR-deduplicated, and WMMA dispatches. */
    }

    requirement def <'OCL-005-28'> TieredGroupedRdna4MoeKernels {
        @NormativeRef {
            'standard' = "AMD RDNA4 ISA";
            volume = "ISA Reference";
            clause = "Tiered VRAM and pinned-host expert remap in grouped WMMA and CSR-dedup MoE kernels";
            normType = "shall";
        }
        doc /* RDNA4 grouped MoE kernels shall resolve resident and host-pinned expert weights through optional remap tables. */
    }

}

package OpenCLBlocks {
    doc /* Structural contract for the standalone OpenCLComputeBackend component (REQ-008, REQ-009, REQ-010, REQ-011). */
    private import OpenCLTypes::*;
    private import OpenCLRequirements::*;

    part def OpenCLComputeBackend {
        doc /* Self-contained dlopen OpenCL 1.2/3.0 Compute::Backend targeting AMD gfx1200, Polaris, NVIDIA Kepler, and Maxwell. */
        item runtime_artifact : OpenCLRuntimeArtifact;
        attribute parity_profile : KernelParityProfile;
        attribute implementation : LibraryImplementationProfile;

        assert satisfy requirement ocl001 : DynamicLoaderRequirement by runtime_artifact;
        assert satisfy requirement ocl002 : OpenCL12KernelPortabilityRequirement by parity_profile;
        assert satisfy requirement ocl003 : DeviceResourceSafetyRequirement by runtime_artifact;
        assert satisfy requirement ocl004 : StdlibOnlyIsolationRequirement by implementation;
        assert satisfy requirement ocl005 : HardwareModelKernelHierarchyRequirement by parity_profile;
    }
}

package OpenCLVerification {
    doc /* Verification objectives for userspace/libs/opencl requirements OCL-001..OCL-005 (REQ-007, REQ-008, REQ-009, REQ-010, REQ-011). */
    private import OpenCLRequirements::*;
    private import OpenCLBlocks::*;
    private import OpenCLStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyOCL001 {
        doc /* Traces requirement OCL-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "OCL-001";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/Loader.hpp, userspace/libs/opencl/src/Loader.cpp";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DynamicLoaderRequirement;
        }
    }

    verification def TraceOCL00101 {
        doc /* Traces leaf requirement OCL-001-01 to Loader.hpp. */
        @VerificationTrace {
            requirementId = "OCL-001-01";
            parentRequirementId = "OCL-001";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/Loader.hpp";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DynamicLoaderRequirementLoaderHdr;
        }
    }

    verification def TraceOCL00102 {
        doc /* Traces leaf requirement OCL-001-02 to Loader.cpp. */
        @VerificationTrace {
            requirementId = "OCL-001-02";
            parentRequirementId = "OCL-001";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/Loader.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DynamicLoaderRequirementLoaderImpl;
        }
    }

    verification def VerifyOCL002 {
        doc /* Traces requirement OCL-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "OCL-002";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/Kernels.hpp, userspace/libs/opencl/src/Kernels.cpp, userspace/libs/opencl/kernels/generic/Common.cl, userspace/libs/opencl/kernels/generic/Core.cl, userspace/libs/opencl/kernels/generic/Quant.cl, userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCL12KernelPortabilityRequirement;
        }
    }

    verification def TraceOCL00201 {
        doc /* Traces leaf requirement OCL-002-01 to Kernels.hpp. */
        @VerificationTrace {
            requirementId = "OCL-002-01";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/Kernels.hpp";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCL12KernelPortabilityRequirementKernelsHdr;
        }
    }

    verification def TraceOCL00202 {
        doc /* Traces leaf requirement OCL-002-02 to Kernels.cpp. */
        @VerificationTrace {
            requirementId = "OCL-002-02";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCL12KernelPortabilityRequirementKernelsImpl;
        }
    }

    verification def TraceOCL00203 {
        doc /* Traces leaf requirement OCL-002-03 to Common.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-03";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Common.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCL12KernelPortabilityRequirementCommonCl;
        }
    }

    verification def TraceOCL00204 {
        doc /* Traces leaf requirement OCL-002-04 to Core.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-04";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Core.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCL12KernelPortabilityRequirementCoreCl;
        }
    }

    verification def TraceOCL00205 {
        doc /* Traces leaf requirement OCL-002-05 to Quant.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-05";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Quant.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCL12KernelPortabilityRequirementQuantCl;
        }
    }

    verification def TraceOCL00206 {
        doc /* Traces leaf requirement OCL-002-06 to Qwen35.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-06";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCL12KernelPortabilityRequirementQwen35Cl;
        }
    }

    verification def VerifyOCL003 {
        doc /* Traces requirement OCL-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "OCL-003";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/OpenCLBackend.hpp, userspace/libs/opencl/include/opencl/OpenCLDeviceTypes.hpp, userspace/libs/opencl/src/OpenCLBackendInternal.hpp, userspace/libs/opencl/src/OpenCLBackend.cpp, userspace/libs/opencl/src/OpenCLBackendTransfer.cpp, userspace/libs/opencl/src/OpenCLBackendKernels.cpp, userspace/libs/opencl/src/OpenCLBackendAttention.cpp, userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp, userspace/libs/opencl/src/OpenCLBackendMatMul.cpp, userspace/libs/opencl/src/OpenCLBackendMoe.cpp, userspace/libs/opencl/src/OpenCLBackendOps.cpp, userspace/libs/opencl/src/OpenCLBackendNormRope.cpp, userspace/libs/opencl/src/OpenCLBackendQwen35.cpp";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirement;
        }
    }

    verification def TraceOCL00301 {
        doc /* Traces leaf requirement OCL-003-01 to OpenCLBackend.hpp. */
        @VerificationTrace {
            requirementId = "OCL-003-01";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/OpenCLBackend.hpp";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendHdr;
        }
    }

    verification def TraceOCL00302 {
        doc /* Traces leaf requirement OCL-003-02 to OpenCLBackendInternal.hpp. */
        @VerificationTrace {
            requirementId = "OCL-003-02";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendInternal.hpp";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementInternalHdr;
        }
    }

    verification def TraceOCL00303 {
        doc /* Traces leaf requirement OCL-003-03 to OpenCLBackend.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-03";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackend.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendImpl;
        }
    }

    verification def TraceOCL00304 {
        doc /* Traces leaf requirement OCL-003-04 to OpenCLBackendKernels.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-04";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendKernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendKernels;
        }
    }

    verification def TraceOCL00305 {
        doc /* Traces leaf requirement OCL-003-05 to OpenCLBackendAttention.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-05";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendAttention.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendAttention;
        }
    }

    verification def TraceOCL00306 {
        doc /* Traces leaf requirement OCL-003-06 to OpenCLBackendMatMul.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-06";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendMatMul.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendMatMul;
        }
    }

    verification def TraceOCL00307 {
        doc /* Traces leaf requirement OCL-003-07 to OpenCLBackendMoe.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-07";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendMoe.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendMoe;
        }
    }

    verification def TraceOCL00308 {
        doc /* Traces leaf requirement OCL-003-08 to OpenCLBackendOps.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-08";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendOps;
        }
    }

    verification def TraceOCL00309 {
        doc /* Traces leaf requirement OCL-003-09 to OpenCLBackendQwen35.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-09";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendQwen35.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementBackendQwen35;
        }
    }

    verification def TraceOCL00310 {
        doc /* Traces leaf requirement OCL-003-10 to OpenCLDeviceTypes.hpp. */
        @VerificationTrace {
            requirementId = "OCL-003-10";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/OpenCLDeviceTypes.hpp";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementDeviceTypesHdr;
        }
    }

    verification def TraceOCL00311 {
        doc /* Traces leaf requirement OCL-003-11 to OpenCLBackendTransfer.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-11";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendTransfer.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementTransfer;
        }
    }

    verification def TraceOCL00312 {
        doc /* Traces leaf requirement OCL-003-12 to OpenCLBackendAttentionBatch.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-12";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementAttentionBatch;
        }
    }

    verification def TraceOCL00313 {
        doc /* Traces leaf requirement OCL-003-13 to OpenCLBackendNormRope.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-13";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendNormRope.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeviceResourceSafetyRequirementNormRope;
        }
    }

    verification def VerifyOCL004 {
        doc /* Traces requirement OCL-004 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "OCL-004";
            subsystem = "opencl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/CMakeLists.txt";
            smtProof = "userspace/libs/opencl/verification/smt/opencl_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }

    verification def VerifyOCL005 {
        doc /* Traces requirement OCL-005 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : HardwareModelKernelHierarchyRequirement;
        }
    }

    verification def TraceOCL00501 {
        doc /* Traces leaf requirement OCL-005-01 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-01";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf01;
        }
    }

    verification def TraceOCL00502 {
        doc /* Traces leaf requirement OCL-005-02 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-02";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf02;
        }
    }

    verification def TraceOCL00503 {
        doc /* Traces leaf requirement OCL-005-03 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-03";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf03;
        }
    }

    verification def TraceOCL00504 {
        doc /* Traces leaf requirement OCL-005-04 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-04";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf04;
        }
    }

    verification def TraceOCL00505 {
        doc /* Traces leaf requirement OCL-005-05 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-05";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf05;
        }
    }

    verification def TraceOCL00506 {
        doc /* Traces leaf requirement OCL-005-06 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-06";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf06;
        }
    }

    verification def TraceOCL00507 {
        doc /* Traces leaf requirement OCL-005-07 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-07";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf07;
        }
    }

    verification def TraceOCL00508 {
        doc /* Traces leaf requirement OCL-005-08 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-08";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf08;
        }
    }

    verification def TraceOCL00509 {
        doc /* Traces leaf requirement OCL-005-09 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-09";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf09;
        }
    }

    verification def TraceOCL00510 {
        doc /* Traces leaf requirement OCL-005-10 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-10";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf10;
        }
    }

    verification def TraceOCL00511 {
        doc /* Traces leaf requirement OCL-005-11 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-11";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf11;
        }
    }

    verification def TraceOCL00512 {
        doc /* Traces leaf requirement OCL-005-12 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-12";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf12;
        }
    }

    verification def TraceOCL00513 {
        doc /* Traces leaf requirement OCL-005-13 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-13";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf13;
        }
    }

    verification def TraceOCL00514 {
        doc /* Traces leaf requirement OCL-005-14 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-14";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf14;
        }
    }

    verification def TraceOCL00515 {
        doc /* Traces leaf requirement OCL-005-15 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-15";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf15;
        }
    }

    verification def TraceOCL00516 {
        doc /* Traces leaf requirement OCL-005-16 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-16";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf16;
        }
    }

    verification def TraceOCL00517 {
        doc /* Traces leaf requirement OCL-005-17 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-17";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf17;
        }
    }

    verification def TraceOCL00518 {
        doc /* Traces leaf requirement OCL-005-18 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-18";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf18;
        }
    }

    verification def TraceOCL00519 {
        doc /* Traces leaf requirement OCL-005-19 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-19";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf19;
        }
    }

    verification def TraceOCL00520 {
        doc /* Traces leaf requirement OCL-005-20 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-20";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf20;
        }
    }

    verification def TraceOCL00521 {
        doc /* Traces leaf requirement OCL-005-21 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-21";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf21;
        }
    }

    verification def TraceOCL00522 {
        doc /* Traces leaf requirement OCL-005-22 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-22";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf22;
        }
    }

    verification def TraceOCL00523 {
        doc /* Traces leaf requirement OCL-005-23 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-23";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf23;
        }
    }

    verification def TraceOCL00524 {
        doc /* Traces leaf requirement OCL-005-24 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-24";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf24;
        }
    }

    verification def TraceOCL00525 {
        doc /* Traces leaf requirement OCL-005-25 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-25";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf25;
        }
    }

    verification def TraceOCL00526 {
        doc /* Traces leaf requirement OCL-005-26 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-26";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : RDNA4OCL005Leaf26;
        }
    }

    verification def TraceOCL00207 {
        doc /* Traces leaf requirement OCL-002-07 to userspace/libs/opencl/kernels/generic/Common.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-07";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Common.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : CommonOCL002Leaf07;
        }
    }

    verification def TraceOCL00208 {
        doc /* Traces leaf requirement OCL-002-08 to userspace/libs/opencl/kernels/generic/Core.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-08";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Core.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : CoreOCL002Leaf08;
        }
    }

    verification def TraceOCL00209 {
        doc /* Traces leaf requirement OCL-002-09 to userspace/libs/opencl/kernels/generic/Core.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-09";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Core.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : CoreOCL002Leaf09;
        }
    }

    verification def TraceOCL00210 {
        doc /* Traces leaf requirement OCL-002-10 to userspace/libs/opencl/kernels/generic/Core.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-10";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Core.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : CoreOCL002Leaf10;
        }
    }

    verification def TraceOCL00211 {
        doc /* Traces leaf requirement OCL-002-11 to userspace/libs/opencl/kernels/generic/Core.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-11";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Core.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : CoreOCL002Leaf11;
        }
    }

    verification def TraceOCL00218 {
        doc /* Traces leaf requirement OCL-002-18 to userspace/libs/opencl/kernels/generic/Core.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-18";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Core.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : SingleKeyOCL002Leaf18;
        }
    }

    verification def TraceOCL00219 {
        doc /* Traces leaf requirement OCL-002-19 to userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-19";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : FourTapOCL002Leaf19;
        }
    }

    verification def TraceOCL00212 {
        doc /* Traces leaf requirement OCL-002-12 to userspace/libs/opencl/kernels/generic/Quant.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-12";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Quant.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : QuantOCL002Leaf12;
        }
    }

    verification def TraceOCL00213 {
        doc /* Traces leaf requirement OCL-002-13 to userspace/libs/opencl/kernels/generic/Quant.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-13";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Quant.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : QuantOCL002Leaf13;
        }
    }

    verification def TraceOCL00214 {
        doc /* Traces leaf requirement OCL-002-14 to userspace/libs/opencl/kernels/generic/Quant.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-14";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Quant.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : QuantOCL002Leaf14;
        }
    }

    verification def TraceOCL00215 {
        doc /* Traces leaf requirement OCL-002-15 to userspace/libs/opencl/kernels/generic/Quant.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-15";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Quant.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : QuantOCL002Leaf15;
        }
    }

    verification def TraceOCL00216 {
        doc /* Traces leaf requirement OCL-002-16 to userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-16";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : Qwen35OCL002Leaf16;
        }
    }

    verification def TraceOCL00217 {
        doc /* Traces leaf requirement OCL-002-17 to userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-17";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/qwen/qwen35/Qwen35.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : Qwen35OCL002Leaf17;
        }
    }

    verification def TraceOCL00314 {
        doc /* Traces leaf requirement OCL-003-14 to userspace/libs/opencl/src/OpenCLBackend.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-14";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackend.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendOCL003Leaf14;
        }
    }

    verification def TraceOCL00315 {
        doc /* Traces leaf requirement OCL-003-15 to userspace/libs/opencl/src/OpenCLBackendAttention.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-15";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendAttention.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendAttentionOCL003Leaf15;
        }
    }

    verification def TraceOCL00316 {
        doc /* Traces leaf requirement OCL-003-16 to userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-16";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendAttentionBatchOCL003Leaf16;
        }
    }

    verification def TraceOCL00328 {
        doc /* Traces leaf requirement OCL-003-28 to userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-28";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : ScoreScratchOCL003Leaf28;
        }
    }

    verification def TraceOCL00329 {
        doc /* Traces leaf requirement OCL-003-29 to userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-29";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : ScoreLifetimeOCL003Leaf29;
        }
    }

    verification def TraceOCL00317 {
        doc /* Traces leaf requirement OCL-003-17 to userspace/libs/opencl/src/OpenCLBackendMatMul.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-17";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendMatMul.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendMatMulOCL003Leaf17;
        }
    }

    verification def TraceOCL00323 {
        doc /* Traces leaf requirement OCL-003-23 to userspace/libs/opencl/src/OpenCLBackendMatMul.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-23";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendMatMul.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendMatMulOCL003Leaf23;
        }
    }

    verification def TraceOCL00324 {
        doc /* Traces leaf requirement OCL-003-24 to userspace/libs/opencl/include/opencl/OpenCLDeviceTypes.hpp. */
        @VerificationTrace {
            requirementId = "OCL-003-24";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/include/opencl/OpenCLDeviceTypes.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLDecodeBindingsOCL003Leaf24;
        }
    }

    verification def TraceOCL00325 {
        doc /* Traces leaf requirement OCL-003-25 to userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-25";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendAttentionBatch.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : SingleKeyOCL003Leaf25;
        }
    }

    verification def TraceOCL00326 {
        doc /* Traces leaf requirement OCL-003-26 to userspace/libs/opencl/src/OpenCLBackendTransfer.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-26";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendTransfer.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : StagedUploadOCLLeaf003Leaf26;
        }
    }

    verification def TraceOCL00327 {
        doc /* Traces leaf requirement OCL-003-27 to userspace/libs/opencl/src/OpenCLBackendQwen35.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-27";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendQwen35.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/opencl/verification/tla/OpenCLBackend.tla";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : DeltaPrepareOCLLeaf003Leaf27;
        }
    }

    verification def TraceOCL00318 {
        doc /* Traces leaf requirement OCL-003-18 to userspace/libs/opencl/src/OpenCLBackendMoe.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-18";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendMoe.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendMoeOCL003Leaf18;
        }
    }

    verification def TraceOCL00330 {
        doc /* Traces leaf requirement OCL-003-30 to userspace/libs/opencl/src/OpenCLBackendMoe.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-30";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendMoe.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendMoeOCL003Leaf30;
        }
    }

    verification def TraceOCL00319 {
        doc /* Traces leaf requirement OCL-003-19 to userspace/libs/opencl/src/OpenCLBackendOps.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-19";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendOpsOCL003Leaf19;
        }
    }

    verification def TraceOCL00320 {
        doc /* Traces leaf requirement OCL-003-20 to userspace/libs/opencl/src/OpenCLBackendQwen35.cpp. */
        @VerificationTrace {
            requirementId = "OCL-003-20";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendQwen35.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendQwen35OCL003Leaf20;
        }
    }

    verification def TraceOCL00321 {
        doc /* Traces leaf requirement OCL-003-21 to userspace/libs/opencl/src/OpenCLBackendInternal.hpp. */
        @VerificationTrace {
            requirementId = "OCL-003-21";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendInternal.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendInternalOCL003Leaf21;
        }
    }

    verification def TraceOCL00322 {
        doc /* Traces leaf requirement OCL-003-22 to userspace/libs/opencl/src/OpenCLBackendInternal.hpp. */
        @VerificationTrace {
            requirementId = "OCL-003-22";
            parentRequirementId = "OCL-003";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/src/OpenCLBackendInternal.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : OpenCLBackendInternalOCL003Leaf22;
        }
    }

    verification def TraceOCL00220 {
        doc /* Traces leaf requirement OCL-002-20 to userspace/libs/opencl/kernels/generic/Quant.cl. */
        @VerificationTrace {
            requirementId = "OCL-002-20";
            parentRequirementId = "OCL-002";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/generic/Quant.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : SmallBlockGenericMoeKernels;
        }
    }

    verification def TraceOCL00527 {
        doc /* Traces leaf requirement OCL-005-27 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-27";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : SmallBlockRdna4MoeKernels;
        }
    }

    verification def TraceOCL00528 {
        doc /* Traces leaf requirement OCL-005-28 to userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl. */
        @VerificationTrace {
            requirementId = "OCL-005-28";
            parentRequirementId = "OCL-005";
            subsystem = "opencl";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/opencl/kernels/amd/gfx1200/RDNA4.cl";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/opencl/tests/OpenCLTest.cpp";
        }
        objective {
            verify requirement req : TieredGroupedRdna4MoeKernels;
        }
    }
}
