package ComputeStandards {
    doc /* Standalone normative standards catalog for the reusable compute-backend HAL and C++23 CPU reference backend.
           Scoped strictly to Herald requirements REQ-007, REQ-008, REQ-009, REQ-010, and REQ-011. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/compute. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }

    item GGUF_v3_Spec : NormativeSpecification {
        doc /* GGML Universal File Format v3 Q4_K/Q5_K/Q6_K/Q8_0/IQ4_XS quantized block layouts consumed by quantized matvec and MoE ops. */
        :>> identifier = "GGUF v3";
        :>> title = "GGML Universal File Format Specification (v3, Q4_K/Q5_K/Q6_K/Q8_0/IQ4_XS)";
        :>> version = "v3";
        :>> uri = "https://github.com/ggml-org/ggml/blob/master/docs/gguf.md";
    }

    item Qwen35_ModelSpec : NormativeSpecification {
        doc /* Qwen3.5-4B hybrid Gated DeltaNet + full GQA + MTP architecture operator specification. */
        :>> identifier = "Qwen3.5-4B";
        :>> title = "Qwen3.5-4B Hybrid Gated DeltaNet + GQA + MTP Model Architecture";
        :>> version = "Qwen3.5-4B-Q4_K_M";
        :>> uri = "https://huggingface.co/unsloth/Qwen3.5-4B-MTP-GGUF";
    }

    item Qwen4_ModelSpec : NormativeSpecification {
        doc /* Qwen4-35B-A3B hybrid Hyper-Connections + PLE + DeltaNet + QSA + 256-expert Sparse MoE architecture operator specification. */
        :>> identifier = "Qwen4-35B-A3B";
        :>> title = "Qwen4-35B-A3B Hybrid Hyper-Connections + PLE + DeltaNet + QSA + 256-Expert Sparse MoE";
        :>> version = "Qwen4-35B-A3B-UD-Q4_K_M";
        :>> uri = "https://huggingface.co/unsloth/Qwen4-35B-A3B-GGUF";
    }

    item SysV_AMD64_ABI : NormativeSpecification {
        doc /* System V AMD64 ABI defining baseline x86-64 hardware capabilities including mandatory SSE2. */
        :>> identifier = "System V AMD64 ABI";
        :>> title = "System V Application Binary Interface AMD64 Architecture Processor Supplement";
        :>> version = "1.0";
        :>> uri = "https://gitlab.com/x86-psABIs/x86-64-ABI";
    }

    item AMD_Zen3_ISA : NormativeSpecification {
        doc /* AMD64 / Zen 3 processor programming specification governing AVX2, FMA3, and F16C kernel overrides. */
        :>> identifier = "AMD Zen 3 ISA";
        :>> title = "AMD64 Architecture / Zen 3 AVX2, FMA3, and F16C Extensions";
        :>> version = "Family 19h";
        :>> uri = "https://www.amd.com/en/developer/processor-programming-reference.html";
    }
}

package ComputeTypes {
    doc /* Value types and enumerations for the standalone compute HAL (REQ-008, REQ-009, REQ-010, REQ-011). */
    private import ScalarValues::*;

    enum def BackendKind {
        doc /* Supported compute-backend execution targets under the portable HAL. */
        enum cpu_reference;
        enum opencl;
        enum metal;
        enum native_gfx1200;
    }

    enum def BufferLifecycle {
        doc /* Monotonic lifecycle states of a compute buffer handle. */
        enum unallocated;
        enum allocated;
        enum freed;
    }

    item def ComputeBuffer {
        doc /* Handle and bounds-safety properties of a backend-managed device/host buffer. */
        attribute is_allocated : Boolean;
        attribute has_positive_size : Boolean;
        attribute is_within_bounds : Boolean;
    }

    attribute def KernelDispatchProfile {
        doc /* Operator coverage and validation guarantees of a Compute::Backend implementation. */
        attribute supports_quantized_matvec : Boolean;
        attribute supports_gated_deltanet : Boolean;
        attribute supports_gqa_attention : Boolean;
        attribute supports_sparse_moe_and_hc : Boolean;
        attribute supports_batched_prefill_ops : Boolean;
        attribute checks_shapes_and_bounds : Boolean;
        attribute supports_x86_64_baseline : Boolean;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/compute. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }
}

package ComputeRequirements {
    doc /* Scoped requirements for userspace/libs/compute derived from Herald REQ-007, REQ-008, REQ-009, REQ-010, and REQ-011. */
    private import ComputeTypes::*;
    private import ComputeStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'COMP-001'> BufferSafetyRequirement {
        doc /* Every buffer allocation shall use positive size and support explicit memory-tier tags. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Safe span/buffer bounds and defined memory access";
            normType = "shall";
        }
        subject buf : ComputeBuffer;
        require constraint {
            buf.is_allocated implies (buf.has_positive_size and buf.is_within_bounds)
        }
    }

    requirement def <'COMP-002'> QuantizedMatVecRequirement {
        doc /* The compute backend shall execute core tensor operations within bounded numerical error. */
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "K-Quant Super-Blocks (Q4_K, Q5_K, Q6_K, QK_K = 256), IQ4_XS (256 elems / 136 B), IQ3_S, IQ3_XXS, IQ2_S, IQ2_XS, IQ2_XXS, IQ1_M, Q2_0 (64 elems / 18 B), IQ4_NL (32 elems / 18 B), and Q8_0 (QK8_0 = 32)";
            normType = "shall";
        }
        subject profile : KernelDispatchProfile;
        require constraint {
            profile.supports_quantized_matvec and profile.checks_shapes_and_bounds
        }
    }

    requirement def <'COMP-003'> HybridAttentionOpsRequirement {
        doc /* The compute backend shall implement attention, mixture-of-experts, sampling, and prefill primitives. */
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Model Architecture";
            clause = "Hybrid 3:1 Gated DeltaNet + full GQA operator set";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "Qwen4-35B-A3B";
            volume = "Model Architecture";
            clause = "Hybrid Hyper-Connections + PLE + DeltaNet + QSA + 256-expert Sparse MoE operator set";
            normType = "shall";
        }
        subject profile : KernelDispatchProfile;
        require constraint {
            profile.supports_gated_deltanet
            and profile.supports_gqa_attention
            and profile.supports_sparse_moe_and_hc
            and profile.supports_batched_prefill_ops
            and profile.checks_shapes_and_bounds
        }
    }

    requirement def <'COMP-004'> StdlibOnlyIsolationRequirement {
        doc /* The compute library shall depend only on C++23, standard headers, and the model loader. */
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

    requirement def <'COMP-005'> KernelHierarchyRequirement {
        doc /* The compute library shall separate portable generic kernels from hardware-specific optimisations. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Standard library std::thread, std::atomic, and portable scalar fallback";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "ISA Reference";
            clause = "Baseline x86-64 ISA with mandatory SSE2 vector instructions";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "AMD Zen 3 ISA";
            volume = "ISA Reference";
            clause = "AVX2, FMA3, and F16C runtime-detected via CPUID/XGETBV";
            normType = "shall";
        }
        subject profile : KernelDispatchProfile;
        require constraint {
            profile.supports_x86_64_baseline and profile.checks_shapes_and_bounds
        }
    }

    dependency comp001_standards from BufferSafetyRequirement to ISO_IEC_14882_2024_Cpp23;
    dependency comp002_standards from QuantizedMatVecRequirement to GGUF_v3_Spec;
    dependency comp003_standards from HybridAttentionOpsRequirement to Qwen35_ModelSpec, Qwen4_ModelSpec;
    dependency comp004_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;
    dependency comp005_standards from KernelHierarchyRequirement to ISO_IEC_14882_2024_Cpp23, SysV_AMD64_ABI, AMD_Zen3_ISA;


    requirement def <'COMP-001-01'> BufferSafetyRequirementBackendHdr {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Buffer Lifecycle";
            normType = "shall";
        }
        doc /* The backend header shall define buffer handles and dispatch contracts. */
    }

    requirement def <'COMP-001-18'> StagedUploadCOMPLeaf001Leaf18 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "[span.overview]";
            normType = "shall";
        }
        doc /* The staged upload shall permit immediate reuse of caller memory while preserving the submitted bytes in queue order. */
    }

    requirement def <'COMP-001-02'> BufferSafetyRequirementParamsHdr {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Operator Parameters";
            normType = "shall";
        }
        doc /* The parameter header shall define validated tensor operator descriptors. */
    }

    requirement def <'COMP-001-03'> BufferSafetyRequirementTypesHdr {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Handle Types";
            normType = "shall";
        }
        doc /* The types header shall define memory tier tags and buffer descriptors. */
    }

    requirement def <'COMP-001-04'> BufferSafetyRequirementHostQuantHdr {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Host Quantisation";
            normType = "shall";
        }
        doc /* The host quantisation header shall declare bounded quantisation helpers. */
    }

    requirement def <'COMP-001-05'> BufferSafetyRequirementCpuBackendHdr {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "CPU Backend";
            normType = "shall";
        }
        doc /* The CPU backend header shall declare buffer allocation and tensor dispatch operations. */
    }

    requirement def <'COMP-001-06'> BufferSafetyRequirementCpuBackendInternal {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Internal Dispatch";
            normType = "shall";
        }
        doc /* The internal CPU header shall define validated buffer lookup helpers. */
    }

    requirement def <'COMP-001-07'> BufferSafetyRequirementCpuBackendImpl {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Buffer Allocation";
            normType = "shall";
        }
        doc /* The CPU backend implementation shall reject zero-sized allocations and invalid buffer handles. */
    }

    requirement def <'COMP-001-08'> BufferSafetyRequirementCpuBackendRouting {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Kernel Dispatch";
            normType = "shall";
        }
        doc /* The routing unit shall dispatch tensor operators to validated kernel implementations. */
    }

    requirement def <'COMP-002-01'> QuantizedMatVecRequirementKernelArgsHdr {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "MatMul Arguments";
            normType = "shall";
        }
        doc /* The kernel argument header shall define validated quantised matvec parameter structs. */
    }

    requirement def <'COMP-002-02'> QuantizedMatVecRequirementQuantKernelsHdr {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Quantised MatVec";
            normType = "shall";
        }
        doc /* The quantised kernel header shall declare scalar matvec reference routines. */
    }

    requirement def <'COMP-002-03'> QuantizedMatVecRequirementQuantKernelsImpl {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Quantised MatVec";
            normType = "shall";
        }
        doc /* The quantised kernel implementation shall compute matvec outputs within block bounds. */
    }

    requirement def <'COMP-002-04'> QuantizedMatVecRequirementCpuBackendMatMul {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "MatMul Dispatch";
            normType = "shall";
        }
        doc /* The matmul dispatch unit shall validate matrix dimensions before invoking quantised kernels. */
    }

    requirement def <'COMP-003-01'> HybridAttentionOpsRequirementCoreKernelsHdr {
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Operator Spec";
            clause = "Core Kernels";
            normType = "shall";
        }
        doc /* The core kernel header shall declare normalisation, activation, and attention routines. */
    }

    requirement def <'COMP-003-02'> HybridAttentionOpsRequirementCoreKernelsImpl {
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Operator Spec";
            clause = "Core Kernels";
            normType = "shall";
        }
        doc /* The core kernel implementation shall enforce shape checks across reference tensor operators. */
    }

    requirement def <'COMP-003-03'> HybridAttentionOpsRequirementQwen35KernelsHdr {
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Operator Spec";
            clause = "Hybrid Operators";
            normType = "shall";
        }
        doc /* The Qwen3.5 kernel header shall declare gated DeltaNet and sparse routing routines. */
    }

    requirement def <'COMP-003-04'> HybridAttentionOpsRequirementQwen35KernelsImpl {
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Operator Spec";
            clause = "Hybrid Operators";
            normType = "shall";
        }
        doc /* The Qwen3.5 kernel implementation shall validate hybrid sequence and head bounds. */
    }

    requirement def <'COMP-003-05'> HybridAttentionOpsRequirementCpuBackendAttention {
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Operator Spec";
            clause = "Attention Dispatch";
            normType = "shall";
        }
        doc /* The attention dispatch unit shall verify KV-cache offsets before executing attention kernels. */
    }

    requirement def <'COMP-005-01'> KernelHierarchyRequirementX8664Hdr {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "ABI 1.0";
            clause = "SSE2 Baseline";
            normType = "shall";
        }
        doc /* The x86_64 kernel header shall declare baseline SSE2 override functions. */
    }

    requirement def <'COMP-005-02'> KernelHierarchyRequirementX8664Impl {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "ABI 1.0";
            clause = "SSE2 Baseline";
            normType = "shall";
        }
        doc /* The x86_64 kernel unit shall execute baseline SSE2 vector routines within TCB assumptions. */
    }

    requirement def <'COMP-005-03'> KernelHierarchyRequirementX8664QwenHdr {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "ABI 1.0";
            clause = "SSE2 Qwen3.5";
            normType = "shall";
        }
        doc /* The x86_64 Qwen3.5 header shall declare baseline hybrid operator overrides. */
    }

    requirement def <'COMP-005-04'> KernelHierarchyRequirementX8664QwenImpl {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "ABI 1.0";
            clause = "SSE2 Qwen3.5";
            normType = "shall";
        }
        doc /* The x86_64 Qwen3.5 unit shall execute SSE2 hybrid kernels within TCB assumptions. */
    }

    requirement def <'COMP-005-05'> KernelHierarchyRequirementThreadPoolHdr {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Worker Pool";
            normType = "shall";
        }
        doc /* The thread-pool header shall declare bounded parallel task execution interfaces. */
    }

    requirement def <'COMP-005-06'> KernelHierarchyRequirementThreadPoolImpl {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Worker Pool";
            normType = "shall";
        }
        doc /* The thread-pool implementation shall execute parallel kernel slices across worker threads. */
    }

    requirement def <'COMP-005-07'> KernelHierarchyRequirementZen3Hdr {
        @NormativeRef {
            'standard' = "AMD Zen 3 ISA";
            volume = "Family 19h";
            clause = "AVX2/FMA3";
            normType = "shall";
        }
        doc /* The Zen 3 kernel header shall declare AVX2 and FMA3 override routines. */
    }

    requirement def <'COMP-005-08'> KernelHierarchyRequirementZen3Impl {
        @NormativeRef {
            'standard' = "AMD Zen 3 ISA";
            volume = "Family 19h";
            clause = "AVX2/FMA3";
            normType = "shall";
        }
        doc /* The Zen 3 kernel unit shall execute AVX2 and FMA3 routines within TCB assumptions. */
    }

    requirement def <'COMP-005-09'> KernelHierarchyRequirementZen3QwenHdr {
        @NormativeRef {
            'standard' = "AMD Zen 3 ISA";
            volume = "Family 19h";
            clause = "AVX2/FMA3 Qwen3.5";
            normType = "shall";
        }
        doc /* The Zen 3 Qwen3.5 header shall declare AVX2 hybrid operator overrides. */
    }

    requirement def <'COMP-005-10'> KernelHierarchyRequirementZen3QwenImpl {
        @NormativeRef {
            'standard' = "AMD Zen 3 ISA";
            volume = "Family 19h";
            clause = "AVX2/FMA3 Qwen3.5";
            normType = "shall";
        }
        doc /* The Zen 3 Qwen3.5 unit shall execute AVX2 hybrid kernels within TCB assumptions. */
    }

    requirement def <'COMP-001-09'> BufferSafetyRequirementBackendOpsHdr {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Operator Contracts";
            normType = "shall";
        }
        doc /* The backend operator header shall declare validated dimension contracts for linear, attention, and routing primitives. */
    }

    requirement def <'COMP-001-10'> BufferSafetyRequirementCpuBackendMoeOps {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Expert Routing";
            normType = "shall";
        }
        doc /* The expert routing unit shall validate tensor shapes before dispatching mixture-of-experts and recurrent state kernels. */
    }

    requirement def <'COMP-001-19'> BufferSafetyRequirementCpuBackendMoeTiered {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Tiered Expert Routing";
            normType = "shall";
        }
        doc /* The expert routing unit shall validate remapped expert slices before materialising tiered mixture-of-experts buffers. */
    }

    requirement def <'COMP-002-05'> QuantizedMatVecRequirementCpuBackendMatMulIq {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Extended MatMul";
            normType = "shall";
        }
        doc /* The extended matmul unit shall validate dimensions before dispatching `Q5_K`, `Q6_K`, and `IQ` quantised kernels. */
    }

    requirement def <'COMP-003-06'> HybridAttentionOpsRequirementCpuBackendPrefill {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "Prefill Attention";
            normType = "shall";
        }
        doc /* The prefill attention unit shall validate sequence spans before applying rotary embeddings and batched attention. */
    }

    requirement def <'COMP-005-11'> KernelHierarchyRequirementX8664QuantImpl {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "ISA Reference";
            clause = "SSE2 Quantised Dot Products";
            normType = "shall";
        }
        doc /* The `x86_64` quantised kernel unit shall execute `SSE2` dot-product routines within documented `TCB` bounds. */
    }

    requirement def <'COMP-005-12'> KernelHierarchyRequirementZen3QuantImpl {
        @NormativeRef {
            'standard' = "AMD Zen 3 ISA";
            volume = "Family 19h";
            clause = "AVX2/FMA3 Quantised Dot Products";
            normType = "shall";
        }
        doc /* The Zen 3 quantised kernel unit shall execute `AVX2` and `FMA3` dot-product routines within `TCB` bounds. */
    }


    requirement def <'COMP-001-11'> BackendParamsCOMP001Leaf11 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-001-11";
            normType = "shall";
        }
        doc /* The BackendParams module in compute shall implement assigned library symbols for group 11. */
    }

    requirement def <'COMP-001-12'> BackendParamsCOMP001Leaf12 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-001-12";
            normType = "shall";
        }
        doc /* The BackendParams module in compute shall implement assigned library symbols for group 12. */
    }

    requirement def <'COMP-001-13'> BackendParamsCOMP001Leaf13 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-001-13";
            normType = "shall";
        }
        doc /* The BackendParams module in compute shall implement assigned library symbols for group 13. */
    }

    requirement def <'COMP-001-14'> BackendParamsCOMP001Leaf14 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-001-14";
            normType = "shall";
        }
        doc /* The BackendParams module in compute shall implement assigned library symbols for group 14. */
    }

    requirement def <'COMP-001-15'> BackendParamsCOMP001Leaf15 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-001-15";
            normType = "shall";
        }
        doc /* The BackendParams module in compute shall implement assigned library symbols for group 15. */
    }

    requirement def <'COMP-001-16'> BackendTypesCOMP001Leaf16 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-001-16";
            normType = "shall";
        }
        doc /* The BackendTypes module in compute shall implement assigned library symbols for group 16. */
    }

    requirement def <'COMP-005-13'> Zen3KernelsCOMP005Leaf13 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-005-13";
            normType = "shall";
        }
        doc /* The Zen3Kernels module in compute shall implement assigned library symbols for group 13. */
    }

    requirement def <'COMP-005-15'> Zen3GemmKernelsCOMP005Leaf15 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-005-15";
            normType = "shall";
        }
        doc /* The Zen3GemmKernels module in compute shall implement register-blocked Q8_0 GEMM and parallel AVX2 kernels. */
    }

    requirement def <'COMP-003-07'> CoreKernelsCOMP003Leaf07 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-003-07";
            normType = "shall";
        }
        doc /* The CoreKernels module in compute shall implement assigned library symbols for group 07. */
    }

    requirement def <'COMP-002-06'> KernelArgsCOMP002Leaf06 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-002-06";
            normType = "shall";
        }
        doc /* The KernelArgs module in compute shall implement assigned library symbols for group 06. */
    }

    requirement def <'COMP-002-07'> KernelArgsCOMP002Leaf07 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-002-07";
            normType = "shall";
        }
        doc /* The KernelArgs module in compute shall implement assigned library symbols for group 07. */
    }

    requirement def <'COMP-002-08'> QuantKernelsCOMP002Leaf08 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-002-08";
            normType = "shall";
        }
        doc /* The QuantKernels module in compute shall implement assigned library symbols for group 08. */
    }

    requirement def <'COMP-002-09'> QuantKernelsCOMP002Leaf09 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-002-09";
            normType = "shall";
        }
        doc /* The QuantKernels module in compute shall implement assigned library symbols for group 09. */
    }

    requirement def <'COMP-003-08'> Qwen35KernelsCOMP003Leaf08 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-003-08";
            normType = "shall";
        }
        doc /* The Qwen35Kernels module in compute shall implement assigned library symbols for group 08. */
    }

    requirement def <'COMP-005-14'> X8664KernelsCOMP005Leaf14 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-005-14";
            normType = "shall";
        }
        doc /* The X8664Kernels module in compute shall implement assigned library symbols for group 14. */
    }

    requirement def <'COMP-001-17'> CpuBackendInternalCOMP001Leaf17 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-001-17";
            normType = "shall";
        }
        doc /* The CpuBackendInternal module in compute shall implement assigned library symbols for group 17. */
    }

    requirement def <'COMP-003-09'> CpuBackendPrefillCOMP003Leaf09 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "COMP-003-09";
            normType = "shall";
        }
        doc /* The CpuBackendPrefill module in compute shall implement assigned library symbols for group 09. */
    }
}

package ComputeBlocks {
    doc /* Structural contract for the standalone ComputeHal component (REQ-008, REQ-009, REQ-010, REQ-011). */
    private import ComputeTypes::*;
    private import ComputeRequirements::*;

    part def ComputeHal {
        doc /* Pluggable compute-backend HAL and portable C++23 CPU reference backend providing numerical ground truth for GPU kernels. */
        item active_buffer : ComputeBuffer;
        attribute dispatch_profile : KernelDispatchProfile;
        attribute implementation : LibraryImplementationProfile;

        assert satisfy requirement comp001 : BufferSafetyRequirement by active_buffer;
        assert satisfy requirement comp002 : QuantizedMatVecRequirement by dispatch_profile;
        assert satisfy requirement comp003 : HybridAttentionOpsRequirement by dispatch_profile;
        assert satisfy requirement comp004 : StdlibOnlyIsolationRequirement by implementation;
        assert satisfy requirement comp005 : KernelHierarchyRequirement by dispatch_profile;
    }
}

package ComputeVerification {
    doc /* Verification objectives for userspace/libs/compute requirements COMP-001..COMP-005 (REQ-007, REQ-008, REQ-009, REQ-010, REQ-011). */
    private import ComputeRequirements::*;
    private import ComputeBlocks::*;
    private import ComputeStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyCOMP001 {
        doc /* Traces requirement COMP-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/Backend.hpp, userspace/libs/compute/include/compute/BackendOps.hpp, userspace/libs/compute/include/compute/BackendParams.hpp, userspace/libs/compute/include/compute/BackendTypes.hpp, userspace/libs/compute/include/compute/HostQuant.hpp, userspace/libs/compute/include/compute/CpuBackend.hpp, userspace/libs/compute/src/CpuBackendInternal.hpp, userspace/libs/compute/src/CpuBackend.cpp, userspace/libs/compute/src/CpuBackendRouting.cpp, userspace/libs/compute/src/CpuBackendMoeOps.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirement;
        }
    }

    verification def TraceCOMP00101 {
        doc /* Traces leaf requirement COMP-001-01 to Backend.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-01";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/Backend.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementBackendHdr;
        }
    }

    verification def TraceCOMP00118 {
        doc /* Traces leaf requirement COMP-001-18 to Backend.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-18";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/Backend.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : StagedUploadCOMPLeaf001Leaf18;
        }
    }

    verification def TraceCOMP00102 {
        doc /* Traces leaf requirement COMP-001-02 to BackendParams.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-02";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendParams.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementParamsHdr;
        }
    }

    verification def TraceCOMP00103 {
        doc /* Traces leaf requirement COMP-001-03 to BackendTypes.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-03";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendTypes.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementTypesHdr;
        }
    }

    verification def TraceCOMP00104 {
        doc /* Traces leaf requirement COMP-001-04 to HostQuant.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-04";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/HostQuant.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementHostQuantHdr;
        }
    }

    verification def TraceCOMP00105 {
        doc /* Traces leaf requirement COMP-001-05 to CpuBackend.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-05";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/CpuBackend.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementCpuBackendHdr;
        }
    }

    verification def TraceCOMP00106 {
        doc /* Traces leaf requirement COMP-001-06 to CpuBackendInternal.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-06";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendInternal.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementCpuBackendInternal;
        }
    }

    verification def TraceCOMP00107 {
        doc /* Traces leaf requirement COMP-001-07 to CpuBackend.cpp. */
        @VerificationTrace {
            requirementId = "COMP-001-07";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackend.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementCpuBackendImpl;
        }
    }

    verification def TraceCOMP00108 {
        doc /* Traces leaf requirement COMP-001-08 to CpuBackendRouting.cpp. */
        @VerificationTrace {
            requirementId = "COMP-001-08";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendRouting.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementCpuBackendRouting;
        }
    }

    verification def VerifyCOMP002 {
        doc /* Traces requirement COMP-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/KernelArgs.hpp, userspace/libs/compute/kernels/generic/QuantKernels.hpp, userspace/libs/compute/kernels/generic/QuantKernels.cpp, userspace/libs/compute/src/CpuBackendMatMul.cpp, userspace/libs/compute/src/CpuBackendMatMulIq.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantizedMatVecRequirement;
        }
    }

    verification def TraceCOMP00201 {
        doc /* Traces leaf requirement COMP-002-01 to KernelArgs.hpp. */
        @VerificationTrace {
            requirementId = "COMP-002-01";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/KernelArgs.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantizedMatVecRequirementKernelArgsHdr;
        }
    }

    verification def TraceCOMP00202 {
        doc /* Traces leaf requirement COMP-002-02 to QuantKernels.hpp. */
        @VerificationTrace {
            requirementId = "COMP-002-02";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/QuantKernels.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantizedMatVecRequirementQuantKernelsHdr;
        }
    }

    verification def TraceCOMP00203 {
        doc /* Traces leaf requirement COMP-002-03 to QuantKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-002-03";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/QuantKernels.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantizedMatVecRequirementQuantKernelsImpl;
        }
    }

    verification def TraceCOMP00204 {
        doc /* Traces leaf requirement COMP-002-04 to CpuBackendMatMul.cpp. */
        @VerificationTrace {
            requirementId = "COMP-002-04";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendMatMul.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantizedMatVecRequirementCpuBackendMatMul;
        }
    }

    verification def VerifyCOMP003 {
        doc /* Traces requirement COMP-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/CoreKernels.hpp, userspace/libs/compute/kernels/generic/CoreKernels.cpp, userspace/libs/compute/kernels/generic/qwen/qwen35/Qwen35Kernels.hpp, userspace/libs/compute/kernels/generic/qwen/qwen35/Qwen35Kernels.cpp, userspace/libs/compute/src/CpuBackendAttention.cpp, userspace/libs/compute/src/CpuBackendPrefill.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : HybridAttentionOpsRequirement;
        }
    }

    verification def TraceCOMP00301 {
        doc /* Traces leaf requirement COMP-003-01 to CoreKernels.hpp. */
        @VerificationTrace {
            requirementId = "COMP-003-01";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/CoreKernels.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : HybridAttentionOpsRequirementCoreKernelsHdr;
        }
    }

    verification def TraceCOMP00302 {
        doc /* Traces leaf requirement COMP-003-02 to CoreKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-003-02";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/CoreKernels.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : HybridAttentionOpsRequirementCoreKernelsImpl;
        }
    }

    verification def TraceCOMP00303 {
        doc /* Traces leaf requirement COMP-003-03 to Qwen35Kernels.hpp. */
        @VerificationTrace {
            requirementId = "COMP-003-03";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/qwen/qwen35/Qwen35Kernels.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : HybridAttentionOpsRequirementQwen35KernelsHdr;
        }
    }

    verification def TraceCOMP00304 {
        doc /* Traces leaf requirement COMP-003-04 to Qwen35Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-003-04";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/qwen/qwen35/Qwen35Kernels.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : HybridAttentionOpsRequirementQwen35KernelsImpl;
        }
    }

    verification def TraceCOMP00305 {
        doc /* Traces leaf requirement COMP-003-05 to CpuBackendAttention.cpp. */
        @VerificationTrace {
            requirementId = "COMP-003-05";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendAttention.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : HybridAttentionOpsRequirementCpuBackendAttention;
        }
    }

    verification def VerifyCOMP004 {
        doc /* Traces requirement COMP-004 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "COMP-004";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/CMakeLists.txt";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }

    verification def VerifyCOMP005 {
        doc /* Traces requirement COMP-005 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.hpp, userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.cpp, userspace/libs/compute/kernels/x86_64/generic/X8664QuantKernels.cpp, userspace/libs/compute/kernels/x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.hpp, userspace/libs/compute/kernels/x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.cpp, userspace/libs/compute/kernels/x86_64/generic/ThreadPool.hpp, userspace/libs/compute/kernels/x86_64/generic/ThreadPool.cpp, userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.hpp, userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.cpp, userspace/libs/compute/kernels/amd/zen3/Zen3QuantKernels.cpp, userspace/libs/compute/kernels/amd/zen3/Zen3GemmKernels.cpp, userspace/libs/compute/kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.hpp, userspace/libs/compute/kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirement;
        }
    }

    verification def TraceCOMP00501 {
        doc /* Traces leaf requirement COMP-005-01 to X8664Kernels.hpp. */
        @VerificationTrace {
            requirementId = "COMP-005-01";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementX8664Hdr;
        }
    }

    verification def TraceCOMP00502 {
        doc /* Traces leaf requirement COMP-005-02 to X8664Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-02";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementX8664Impl;
        }
    }

    verification def TraceCOMP00503 {
        doc /* Traces leaf requirement COMP-005-03 to X8664Qwen35Kernels.hpp. */
        @VerificationTrace {
            requirementId = "COMP-005-03";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementX8664QwenHdr;
        }
    }

    verification def TraceCOMP00504 {
        doc /* Traces leaf requirement COMP-005-04 to X8664Qwen35Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-04";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/qwen/qwen35/X8664Qwen35Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementX8664QwenImpl;
        }
    }

    verification def TraceCOMP00505 {
        doc /* Traces leaf requirement COMP-005-05 to ThreadPool.hpp. */
        @VerificationTrace {
            requirementId = "COMP-005-05";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/ThreadPool.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementThreadPoolHdr;
        }
    }

    verification def TraceCOMP00506 {
        doc /* Traces leaf requirement COMP-005-06 to ThreadPool.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-06";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/ThreadPool.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementThreadPoolImpl;
        }
    }

    verification def TraceCOMP00507 {
        doc /* Traces leaf requirement COMP-005-07 to Zen3Kernels.hpp. */
        @VerificationTrace {
            requirementId = "COMP-005-07";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementZen3Hdr;
        }
    }

    verification def TraceCOMP00508 {
        doc /* Traces leaf requirement COMP-005-08 to Zen3Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-08";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementZen3Impl;
        }
    }

    verification def TraceCOMP00509 {
        doc /* Traces leaf requirement COMP-005-09 to Zen3Qwen35Kernels.hpp. */
        @VerificationTrace {
            requirementId = "COMP-005-09";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementZen3QwenHdr;
        }
    }

    verification def TraceCOMP00510 {
        doc /* Traces leaf requirement COMP-005-10 to Zen3Qwen35Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-10";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/amd/zen3/qwen/qwen35/Zen3Qwen35Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementZen3QwenImpl;
        }
    }

    verification def TraceCOMP00109 {
        doc /* Traces leaf requirement COMP-001-09 to BackendOps.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-09";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendOps.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementBackendOpsHdr;
        }
    }

    verification def TraceCOMP00110 {
        doc /* Traces leaf requirement COMP-001-10 to CpuBackendMoeOps.cpp. */
        @VerificationTrace {
            requirementId = "COMP-001-10";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendMoeOps.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementCpuBackendMoeOps;
        }
    }

    verification def TraceCOMP00119 {
        doc /* Traces leaf requirement COMP-001-19 to CpuBackendMoeOps.cpp. */
        @VerificationTrace {
            requirementId = "COMP-001-19";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendMoeOps.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BufferSafetyRequirementCpuBackendMoeTiered;
        }
    }

    verification def TraceCOMP00205 {
        doc /* Traces leaf requirement COMP-002-05 to CpuBackendMatMulIq.cpp. */
        @VerificationTrace {
            requirementId = "COMP-002-05";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendMatMulIq.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantizedMatVecRequirementCpuBackendMatMulIq;
        }
    }

    verification def TraceCOMP00306 {
        doc /* Traces leaf requirement COMP-003-06 to CpuBackendPrefill.cpp. */
        @VerificationTrace {
            requirementId = "COMP-003-06";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendPrefill.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : HybridAttentionOpsRequirementCpuBackendPrefill;
        }
    }

    verification def TraceCOMP00511 {
        doc /* Traces leaf requirement COMP-005-11 to X8664QuantKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-11";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/X8664QuantKernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementX8664QuantImpl;
        }
    }

    verification def TraceCOMP00512 {
        doc /* Traces leaf requirement COMP-005-12 to Zen3QuantKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-12";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/amd/zen3/Zen3QuantKernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelHierarchyRequirementZen3QuantImpl;
        }
    }

    verification def TraceCOMP00111 {
        doc /* Traces leaf requirement COMP-001-11 to userspace/libs/compute/include/compute/BackendParams.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-11";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendParams.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BackendParamsCOMP001Leaf11;
        }
    }

    verification def TraceCOMP00112 {
        doc /* Traces leaf requirement COMP-001-12 to userspace/libs/compute/include/compute/BackendParams.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-12";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendParams.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BackendParamsCOMP001Leaf12;
        }
    }

    verification def TraceCOMP00113 {
        doc /* Traces leaf requirement COMP-001-13 to userspace/libs/compute/include/compute/BackendParams.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-13";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendParams.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BackendParamsCOMP001Leaf13;
        }
    }

    verification def TraceCOMP00114 {
        doc /* Traces leaf requirement COMP-001-14 to userspace/libs/compute/include/compute/BackendParams.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-14";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendParams.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BackendParamsCOMP001Leaf14;
        }
    }

    verification def TraceCOMP00115 {
        doc /* Traces leaf requirement COMP-001-15 to userspace/libs/compute/include/compute/BackendParams.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-15";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendParams.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BackendParamsCOMP001Leaf15;
        }
    }

    verification def TraceCOMP00116 {
        doc /* Traces leaf requirement COMP-001-16 to userspace/libs/compute/include/compute/BackendTypes.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-16";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/include/compute/BackendTypes.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : BackendTypesCOMP001Leaf16;
        }
    }

    verification def TraceCOMP00513 {
        doc /* Traces leaf requirement COMP-005-13 to userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-13";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/amd/zen3/Zen3Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : Zen3KernelsCOMP005Leaf13;
        }
    }

    verification def TraceCOMP00515 {
        doc /* Traces leaf requirement COMP-005-15 to userspace/libs/compute/kernels/amd/zen3/Zen3GemmKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-15";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/amd/zen3/Zen3GemmKernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : Zen3GemmKernelsCOMP005Leaf15;
        }
    }

    verification def TraceCOMP00307 {
        doc /* Traces leaf requirement COMP-003-07 to userspace/libs/compute/kernels/generic/CoreKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-003-07";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/CoreKernels.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : CoreKernelsCOMP003Leaf07;
        }
    }

    verification def TraceCOMP00206 {
        doc /* Traces leaf requirement COMP-002-06 to userspace/libs/compute/kernels/generic/KernelArgs.hpp. */
        @VerificationTrace {
            requirementId = "COMP-002-06";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/KernelArgs.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelArgsCOMP002Leaf06;
        }
    }

    verification def TraceCOMP00207 {
        doc /* Traces leaf requirement COMP-002-07 to userspace/libs/compute/kernels/generic/KernelArgs.hpp. */
        @VerificationTrace {
            requirementId = "COMP-002-07";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/KernelArgs.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : KernelArgsCOMP002Leaf07;
        }
    }

    verification def TraceCOMP00208 {
        doc /* Traces leaf requirement COMP-002-08 to userspace/libs/compute/kernels/generic/QuantKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-002-08";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/QuantKernels.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantKernelsCOMP002Leaf08;
        }
    }

    verification def TraceCOMP00209 {
        doc /* Traces leaf requirement COMP-002-09 to userspace/libs/compute/kernels/generic/QuantKernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-002-09";
            parentRequirementId = "COMP-002";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/QuantKernels.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : QuantKernelsCOMP002Leaf09;
        }
    }

    verification def TraceCOMP00308 {
        doc /* Traces leaf requirement COMP-003-08 to userspace/libs/compute/kernels/generic/qwen/qwen35/Qwen35Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-003-08";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/generic/qwen/qwen35/Qwen35Kernels.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : Qwen35KernelsCOMP003Leaf08;
        }
    }

    verification def TraceCOMP00514 {
        doc /* Traces leaf requirement COMP-005-14 to userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.cpp. */
        @VerificationTrace {
            requirementId = "COMP-005-14";
            parentRequirementId = "COMP-005";
            subsystem = "compute";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/kernels/x86_64/generic/X8664Kernels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : X8664KernelsCOMP005Leaf14;
        }
    }

    verification def TraceCOMP00117 {
        doc /* Traces leaf requirement COMP-001-17 to userspace/libs/compute/src/CpuBackendInternal.hpp. */
        @VerificationTrace {
            requirementId = "COMP-001-17";
            parentRequirementId = "COMP-001";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendInternal.hpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : CpuBackendInternalCOMP001Leaf17;
        }
    }

    verification def TraceCOMP00309 {
        doc /* Traces leaf requirement COMP-003-09 to userspace/libs/compute/src/CpuBackendPrefill.cpp. */
        @VerificationTrace {
            requirementId = "COMP-003-09";
            parentRequirementId = "COMP-003";
            subsystem = "compute";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/compute/src/CpuBackendPrefill.cpp";
            smtProof = "userspace/libs/compute/verification/smt/compute_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/compute/verification/tla/ComputeBackend.tla";
            runtimeTest = "userspace/libs/compute/tests/ComputeTest.cpp";
        }
        objective {
            verify requirement req : CpuBackendPrefillCOMP003Leaf09;
        }
    }
}
