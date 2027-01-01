// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / OCL-001, OCL-002, OCL-003.
#include "../src/OpenCLBackendInternal.hpp"
#include "compute/CpuBackend.hpp"
#include "gguf/Quant.hpp"
#include "opencl/Kernels.hpp"
#include "opencl/OpenCLBackend.hpp"
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// @brief Standalone offline and live-GPU oracle parity tests for `lib/opencl` (`REQ-007`..`REQ-011`).
namespace {

/// @brief Verifies a boolean condition and aborts with diagnostics on failure.
/// @param[in] condition Predicate expected to evaluate to `true`.
/// @param[in] label Descriptive assertion label.
/// @throws None (stops process on failure).
void expect(bool condition, std::string_view label)
{
    EXPECT_TRUE(condition) << label;
}

/// @brief Checks approximate floating-point equality against CPU oracle.
/// @param[in] actual GPU output value.
/// @param[in] expected CPU reference value.
/// @param[in] tol Absolute tolerance.
/// @return `true` when `|actual - expected| <= tol`.
/// @throws None (noexcept).
[[nodiscard]] bool approx(float actual, float expected, float tol = 1e-3F) noexcept
{
    return std::abs(actual - expected) <= tol;
}

/// @brief Uploads host floats to a backend buffer.
/// @param[in,out] backend Target backend.
/// @param[in] data Host float values.
/// @return Allocated `compute::BufferId`.
/// @throws None (aborts via `expect` on failure).
compute::BufferId uploadFloats(compute::Backend& backend, const std::vector<float>& data)
{
    const auto id = backend.allocate(data.size() * sizeof(float));
    expect(id.has_value(), "allocate float buffer");
    expect(backend.upload(*id, std::as_bytes(std::span(data))).has_value(), "upload float buffer");
    return *id;
}

/// @brief Downloads floats from a backend buffer.
/// @param[in] backend Source backend.
/// @param[in] id Source buffer handle.
/// @param[in] count Number of floats.
/// @return Host vector of floats.
/// @throws None (aborts via `expect` on failure).
std::vector<float> downloadFloats(const compute::Backend& backend, compute::BufferId id, std::size_t count)
{
    std::vector<float> out(count, 0.0F);
    expect(backend.download(id, std::as_writable_bytes(std::span(out))).has_value(), "download float buffer");
    return out;
}

/// @brief Verifies offline loader error handling and embedded OpenCL 1.2 kernel coverage (`OCL-001`, `OCL-002`).
/// @throws None (aborts via `expect` on failure).
void testOfflineLoaderAndKernelSource()
{
    const auto missing = opencl::OpenCLBackend::create(
        opencl::DeviceSelection { .preferGpu = true, .deviceIndex = 0, .libraryPath = "/nonexistent/libOpenCL.so.99" });
    expect(!missing.has_value() && missing.error() == compute::ErrorCode::NotSupported,
        "missing OpenCL ICD returns NotSupported");
    expect(opencl::OpenCLBackend::enumerateDeviceCount(
               opencl::DeviceSelection { .preferGpu = true, .libraryPath = "/nonexistent/libOpenCL.so.99" })
            == 0,
        "enumerateDeviceCount returns 0 for missing OpenCL ICD");

    expect(opencl::detectHardwareProfile("Advanced Micro Devices, Inc.", "gfx1200") == "amd/gfx1200",
        "detectHardwareProfile matches AMD gfx1200");
    expect(opencl::detectHardwareProfile("", "gfx1200") == "amd/gfx1200",
        "detectHardwareProfile matches gfx1200 with empty vendor");
    expect(opencl::detectHardwareProfile("NVIDIA Corporation", "GeForce GTX 970") == "generic",
        "detectHardwareProfile falls back to generic for unknown GPU");

    const auto genericSources = opencl::kernelSourcesForProfile("generic");
    expect(genericSources.size() == 4, "generic profile returns 4 OpenCL source units");
    std::string genericAll;
    for (const auto s : genericSources)
        genericAll.append(s);

    constexpr std::array<std::string_view, 72> requiredGenericKernels { "herald_add", "herald_rms_norm",
        "herald_silu_mul", "herald_softmax", "herald_rope", "herald_matvec_f32", "herald_matvec_q4_k",
        "herald_matvec_q5_k", "herald_matvec_q6_k", "herald_matvec_q8_0", "herald_fused_swiglu_q8_0",
        "herald_hc_up_combine_q8_0", "herald_gated_deltanet_step", "herald_gqa_attention", "herald_split_interleaved",
        "herald_head_rms_norm", "herald_sigmoid_mul", "herald_kv_cache_append", "herald_kv_cache_append_quant",
        "herald_causal_conv1d_silu", "herald_deltanet_prepare", "herald_gated_rms_norm_silu", "herald_add_rms_norm",
        "herald_fused_swiglu_q4_k", "herald_embedding_lookup_f32", "herald_embedding_lookup_q4_k",
        "herald_embedding_lookup_q5_k", "herald_embedding_lookup_q6_k", "herald_argmax_stage1", "herald_argmax_stage2",
        "herald_argmax_batch_stage1", "herald_argmax_batch_stage2", "herald_topk_batch_stage1",
        "herald_topk_batch_stage2", "herald_filter_logits_above", "herald_copy_float_slice", "herald_matmat_f32",
        "herald_matmat_q4_k", "herald_matmat_q5_k", "herald_matmat_q6_k", "herald_matmat_q8_0",
        "herald_embedding_lookup_batch_f32", "herald_embedding_lookup_batch_q4_k", "herald_embedding_lookup_batch_q5_k",
        "herald_embedding_lookup_batch_q6_k", "herald_rms_norm_batch", "herald_add_rms_norm_batch", "herald_rope_batch",
        "herald_kv_cache_append_batch", "herald_kv_cache_append_batch_quant", "herald_causal_conv1d_silu_batch",
        "herald_causal_conv1d_silu_batch_snap", "herald_deltanet_prepare_batch", "herald_gated_deltanet_batch",
        "herald_gated_deltanet_batch_snap", "herald_gqa_attention_batch", "herald_grouped_rms_norm",
        "herald_hc_activate_lo", "herald_hc_combine_streams", "herald_hc_residual_inject", "herald_moe_topk_router",
        "herald_moe_weighted_combine", "herald_moe_matvec_f32", "herald_moe_matvec_q4_k", "herald_moe_matvec_q5_k",
        "herald_moe_matvec_q6_k", "herald_moe_matvec_q8_0", "herald_moe_matvec_iq4_xs", "herald_moe_fused_swiglu_q4_k",
        "herald_moe_fused_swiglu_q5_k", "herald_moe_fused_swiglu_iq4_xs", "herald_copy_float_slice_batch" };
    for (const auto name : requiredGenericKernels)
        expect(genericAll.find(name) != std::string::npos, "generic OpenCL sources contain kernel");

    const auto rdna4Sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    expect(rdna4Sources.size() == 5, "amd/gfx1200 profile returns 5 OpenCL source units");
    constexpr std::array<std::string_view, 32> requiredRdna4Overrides { "herald_amd_gfx1200_matvec_f32",
        "herald_amd_gfx1200_matvec_f32_splitk", "herald_amd_gfx1200_hc_up_combine_q8_0",
        "herald_amd_gfx1200_moe_topk_router", "herald_amd_gfx1200_gated_deltanet_step",
        "herald_amd_gfx1200_hc_residual_inject_and_norm", "herald_amd_gfx1200_head_rms_norm_sigmoid_mul",
        "herald_amd_gfx1200_matvec_q4_k", "herald_amd_gfx1200_matvec_q5_k", "herald_amd_gfx1200_matvec_q6_k",
        "herald_amd_gfx1200_matvec_q8_0", "herald_amd_gfx1200_matvec_q8_0_splitk",
        "herald_amd_gfx1200_fused_swiglu_q4_k", "herald_amd_gfx1200_fused_swiglu_q8_0",
        "herald_amd_gfx1200_matmat_small_q4_k", "herald_amd_gfx1200_matmat_small_q5_k",
        "herald_amd_gfx1200_matmat_small_q6_k", "herald_amd_gfx1200_matmat_wmma_q4_k",
        "herald_amd_gfx1200_matmat_wmma_q5_k", "herald_amd_gfx1200_matmat_wmma_q6_k",
        "herald_amd_gfx1200_gated_deltanet_batch", "herald_amd_gfx1200_gqa_splitk_stage1",
        "herald_amd_gfx1200_gqa_splitk_combine", "herald_amd_gfx1200_moe_matvec_q4_k",
        "herald_amd_gfx1200_moe_matvec_q5_k", "herald_amd_gfx1200_moe_matvec_q6_k",
        "herald_amd_gfx1200_moe_matvec_q8_0", "herald_amd_gfx1200_moe_matvec_iq4_xs",
        "herald_amd_gfx1200_moe_fused_swiglu_q4_k", "herald_amd_gfx1200_moe_fused_swiglu_q5_k",
        "herald_amd_gfx1200_moe_fused_swiglu_iq4_xs", "herald_amd_gfx1200_matmat_wmma_q8_0" };
    for (const auto name : requiredRdna4Overrides)
        expect(rdna4Sources.back().find(name) != std::string_view::npos, "amd/gfx1200 OpenCL source contains override");
}

/// @brief Compares all OpenCL kernels against `compute::CpuBackend` when a live OpenCL ICD is present (`OCL-002`,
/// `OCL-003`, `OCL-005`).
/// @param[in] profile Kernel selection profile to verify (`Generic` or `Auto`).
/// @throws None (aborts via `expect` on parity failure).
void testLiveOracleParityIfAvailable(compute::KernelProfile profile)
{
    auto ocl = opencl::OpenCLBackend::create(opencl::DeviceSelection { .kernelProfile = profile });
    if (!ocl) {
        std::cout << "OpenCL runtime unavailable in this environment; skipping live GPU parity checks\n";
        return;
    }

    opencl::OpenCLBackend& gpu = **ocl;
    if (profile == compute::KernelProfile::Generic)
        expect(gpu.info().kernelProfile == "generic", "Generic profile forced on OpenCLBackend");
    else if (gpu.info().deviceName.find("gfx1200") != std::string::npos)
        expect(gpu.info().kernelProfile == "amd/gfx1200", "Auto profile selects amd/gfx1200 on gfx1200");

    compute::CpuBackend cpu(compute::CpuOptions { .profile = compute::KernelProfile::Generic });
    std::cout << "Testing live OpenCL device: " << gpu.info().deviceName << " (profile=" << gpu.info().kernelProfile
              << ")\n";

    const auto checkParity
        = [&](const std::vector<float>& got, const std::vector<float>& ref, std::string_view label, float tol = 1e-3F) {
              expect(got.size() == ref.size(), label);
              for (std::size_t i = 0; i < got.size(); ++i)
                  expect(approx(got[i], ref[i], tol), label);
          };

    const std::vector<float> aData { 1.0F, 2.0F, 3.0F, 4.0F };
    const std::vector<float> bData { 0.5F, -1.0F, 2.5F, 3.0F };
    const std::vector<float> wData { 1.0F, 0.5F, 2.0F, 1.5F };

    auto ca = uploadFloats(cpu, aData), cb = uploadFloats(cpu, bData), cw = uploadFloats(cpu, wData);
    auto cd = *cpu.allocate(4 * sizeof(float));
    auto ga = uploadFloats(gpu, aData), gb = uploadFloats(gpu, bData), gw = uploadFloats(gpu, wData);
    auto gd = *gpu.allocate(4 * sizeof(float));

    expect(cpu.add(cd, ca, cb, 4).has_value() && gpu.add(gd, ga, gb, 4).has_value(), "add ok");
    checkParity(downloadFloats(gpu, gd, 4), downloadFloats(cpu, cd, 4), "add parity");

    expect(
        cpu.rmsNorm(cd, ca, cw, 4, 1e-6F).has_value() && gpu.rmsNorm(gd, ga, gw, 4, 1e-6F).has_value(), "rmsNorm ok");
    checkParity(downloadFloats(gpu, gd, 4), downloadFloats(cpu, cd, 4), "rmsNorm parity");

    expect(cpu.siluMul(cd, ca, cb, 4).has_value() && gpu.siluMul(gd, ga, gb, 4).has_value(), "siluMul ok");
    checkParity(downloadFloats(gpu, gd, 4), downloadFloats(cpu, cd, 4), "siluMul parity");

    expect(cpu.softmax(cd, ca, 4).has_value() && gpu.softmax(gd, ga, 4).has_value(), "softmax ok");
    checkParity(downloadFloats(gpu, gd, 4), downloadFloats(cpu, cd, 4), "softmax parity");

    expect(cpu.rope({ cd, ca, 1, 4, 3, 10000.0F }).has_value() && gpu.rope({ gd, ga, 1, 4, 3, 10000.0F }).has_value(),
        "rope ok");
    checkParity(downloadFloats(gpu, gd, 4), downloadFloats(cpu, cd, 4), "rope parity");

    const std::vector<float> pData { 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F, 7.0F, 8.0F };
    auto cp = uploadFloats(cpu, pData), gp = uploadFloats(gpu, pData);
    auto cpDst = *cpu.allocate(8 * sizeof(float)), gpDst = *gpu.allocate(8 * sizeof(float));
    expect(cpu.rope({ cpDst, cp, 1, 8, 3, 10000.0F, 4 }).has_value()
            && gpu.rope({ gpDst, gp, 1, 8, 3, 10000.0F, 4 }).has_value(),
        "partial rope ok");
    checkParity(downloadFloats(gpu, gpDst, 8), downloadFloats(cpu, cpDst, 8), "partial rope parity");

    const std::vector<float> mData { 1.0F, 2.0F, 3.0F, 4.0F, -1.0F, 0.5F, 2.0F, -2.0F };
    auto cm = uploadFloats(cpu, mData), gm = uploadFloats(gpu, mData);
    auto co2 = *cpu.allocate(2 * sizeof(float)), go2 = *gpu.allocate(2 * sizeof(float));
    expect(
        cpu.matVecF32(co2, cm, ca, 2, 4).has_value() && gpu.matVecF32(go2, gm, ga, 2, 4).has_value(), "matVecF32 ok");
    checkParity(downloadFloats(gpu, go2, 2), downloadFloats(cpu, co2, 2), "matVecF32 parity");

    gguf::BlockQ4K q4 {};
    q4.d         = 0x3C00U;
    q4.dmin      = 0x3800U;
    q4.scales[0] = 3;
    q4.scales[4] = 1;
    std::memset(q4.qs, 0x25, 32);
    auto cq4 = *cpu.allocate(sizeof(q4)), gq4 = *gpu.allocate(sizeof(q4));
    expect(cpu.upload(cq4, std::as_bytes(std::span(&q4, 1))).has_value(), "cpu upload Q4_K");
    expect(gpu.upload(gq4, std::as_bytes(std::span(&q4, 1))).has_value(), "gpu upload Q4_K");
    std::vector<float> v256(256, 0.25F);
    auto cv = uploadFloats(cpu, v256), gv = uploadFloats(gpu, v256);
    auto co1 = *cpu.allocate(sizeof(float)), go1 = *gpu.allocate(sizeof(float));
    expect(cpu.matVecQ4K(co1, cq4, cv, 1, 256).has_value() && gpu.matVecQ4K(go1, gq4, gv, 1, 256).has_value(),
        "matVecQ4K ok");
    checkParity(downloadFloats(gpu, go1, 1), downloadFloats(cpu, co1, 1), "matVecQ4K parity");

    gguf::BlockQ5K q5 {};
    q5.d         = 0x3C00U;
    q5.dmin      = 0x3800U;
    q5.scales[0] = 3;
    q5.scales[1] = 2;
    q5.scales[4] = 1;
    q5.scales[5] = 1;
    std::memset(q5.qs, 0x25, 32);
    std::memset(q5.qh, 0x03, 32);
    auto cq5 = *cpu.allocate(sizeof(q5)), gq5 = *gpu.allocate(sizeof(q5));
    expect(cpu.upload(cq5, std::as_bytes(std::span(&q5, 1))).has_value(), "cpu upload Q5_K");
    expect(gpu.upload(gq5, std::as_bytes(std::span(&q5, 1))).has_value(), "gpu upload Q5_K");
    expect(cpu.matVecQ5K(co1, cq5, cv, 1, 256).has_value() && gpu.matVecQ5K(go1, gq5, gv, 1, 256).has_value(),
        "matVecQ5K ok");
    checkParity(downloadFloats(gpu, go1, 1), downloadFloats(cpu, co1, 1), "matVecQ5K parity");

    gguf::BlockQ6K q6 {};
    q6.d         = 0x3C00U;
    q6.scales[0] = 2;
    q6.ql[0]     = 0x05U;
    q6.qh[0]     = 0x02U;
    auto cq6 = *cpu.allocate(sizeof(q6)), gq6 = *gpu.allocate(sizeof(q6));
    expect(cpu.upload(cq6, std::as_bytes(std::span(&q6, 1))).has_value(), "cpu upload Q6_K");
    expect(gpu.upload(gq6, std::as_bytes(std::span(&q6, 1))).has_value(), "gpu upload Q6_K");
    expect(cpu.matVecQ6K(co1, cq6, cv, 1, 256).has_value() && gpu.matVecQ6K(go1, gq6, gv, 1, 256).has_value(),
        "matVecQ6K ok");
    checkParity(downloadFloats(gpu, go1, 1), downloadFloats(cpu, co1, 1), "matVecQ6K parity");

    const std::vector<float> sInit { 0.1F, 0.2F, 0.3F, 0.4F };
    const std::vector<float> qVec { 1.0F, 0.5F };
    const std::vector<float> kVec { 0.5F, 1.0F };
    const std::vector<float> vVec { 2.0F, -1.0F };
    const std::vector<float> dec { 0.9F };
    const std::vector<float> bet { 0.5F };
    auto cs = uploadFloats(cpu, sInit), cq = uploadFloats(cpu, qVec), ck = uploadFloats(cpu, kVec),
         cv2  = uploadFloats(cpu, vVec);
    auto cdec = uploadFloats(cpu, dec), cbet = uploadFloats(cpu, bet);
    auto gs = uploadFloats(gpu, sInit), gq = uploadFloats(gpu, qVec), gk = uploadFloats(gpu, kVec),
         gv2  = uploadFloats(gpu, vVec);
    auto gdec = uploadFloats(gpu, dec), gbet = uploadFloats(gpu, bet);
    expect(cpu.gatedDeltaNetStep({ co2, cs, cq, ck, cv2, cdec, cbet, 1, 2 }).has_value()
            && gpu.gatedDeltaNetStep({ go2, gs, gq, gk, gv2, gdec, gbet, 1, 2 }).has_value(),
        "gatedDeltaNetStep ok");
    checkParity(downloadFloats(gpu, go2, 2), downloadFloats(cpu, co2, 2), "gatedDeltaNetStep parity");

    const std::vector<float> gqaQ { 1.0F, 0.0F, 0.5F, 1.0F };
    const std::vector<float> kCache { 1.0F, 0.0F, 0.0F, 1.0F };
    const std::vector<float> vCache { 2.0F, 4.0F, 6.0F, 8.0F };
    auto cgq = uploadFloats(cpu, gqaQ), ckc = uploadFloats(cpu, kCache), cvc = uploadFloats(cpu, vCache);
    auto ggq = uploadFloats(gpu, gqaQ), gkc = uploadFloats(gpu, kCache), gvc = uploadFloats(gpu, vCache);
    expect(cpu.gqaAttention({ cd, cgq, ckc, cvc, 2, 1, 2, 2, 0.7071F }).has_value()
            && gpu.gqaAttention({ gd, ggq, gkc, gvc, 2, 1, 2, 2, 0.7071F }).has_value(),
        "gqaAttention ok");
    checkParity(downloadFloats(gpu, gd, 4), downloadFloats(cpu, cd, 4), "gqaAttention parity");

    // Qwen3.5-scale GQA parity: 16 Q heads, 4 KV heads, headDim = 256, seqLen = 128.
    constexpr std::size_t qwenQHeads  = 16;
    constexpr std::size_t qwenKVHeads = 4;
    constexpr std::size_t qwenHeadDim = 256;
    constexpr std::size_t qwenSeqLen  = 128;
    const float qwenScale             = 1.0F / std::sqrt(static_cast<float>(qwenHeadDim));
    std::vector<float> bigQ(qwenQHeads * qwenHeadDim);
    std::vector<float> bigK(qwenSeqLen * qwenKVHeads * qwenHeadDim);
    std::vector<float> bigV(qwenSeqLen * qwenKVHeads * qwenHeadDim);
    for (std::size_t i = 0; i < bigQ.size(); ++i)
        bigQ[i] = std::sin(static_cast<float>(i) * 0.13F);
    for (std::size_t i = 0; i < bigK.size(); ++i)
        bigK[i] = std::cos(static_cast<float>(i) * 0.07F);
    for (std::size_t i = 0; i < bigV.size(); ++i)
        bigV[i] = std::sin(static_cast<float>(i) * 0.03F + 0.5F);
    auto cbq = uploadFloats(cpu, bigQ), cbk = uploadFloats(cpu, bigK), cbv = uploadFloats(cpu, bigV);
    auto cbo = *cpu.allocate(bigQ.size() * sizeof(float));
    auto gbq = uploadFloats(gpu, bigQ), gbk = uploadFloats(gpu, bigK), gbv = uploadFloats(gpu, bigV);
    auto gbo = *gpu.allocate(bigQ.size() * sizeof(float));
    expect(cpu.gqaAttention({ cbo, cbq, cbk, cbv, qwenQHeads, qwenKVHeads, qwenHeadDim, qwenSeqLen, qwenScale })
                .has_value()
            && gpu.gqaAttention({ gbo, gbq, gbk, gbv, qwenQHeads, qwenKVHeads, qwenHeadDim, qwenSeqLen, qwenScale })
                .has_value(),
        "qwen3.5-scale gqaAttention ok");
    checkParity(downloadFloats(gpu, gbo, bigQ.size()), downloadFloats(cpu, cbo, bigQ.size()),
        "qwen3.5-scale gqaAttention parity");

    // Qwen3.5-scale rmsNorm (2560) and softmax (256) parity.
    constexpr std::size_t qwenHidden = 2560;
    std::vector<float> rnX(qwenHidden), rnW(qwenHidden);
    for (std::size_t i = 0; i < qwenHidden; ++i) {
        rnX[i] = std::sin(static_cast<float>(i) * 0.05F);
        rnW[i] = 0.5F + 0.5F * std::cos(static_cast<float>(i) * 0.03F);
    }
    auto crx = uploadFloats(cpu, rnX), crw = uploadFloats(cpu, rnW);
    auto crd = *cpu.allocate(qwenHidden * sizeof(float));
    auto grx = uploadFloats(gpu, rnX), grw = uploadFloats(gpu, rnW);
    auto grd = *gpu.allocate(qwenHidden * sizeof(float));
    expect(cpu.rmsNorm(crd, crx, crw, qwenHidden, 1e-6F).has_value()
            && gpu.rmsNorm(grd, grx, grw, qwenHidden, 1e-6F).has_value(),
        "qwen3.5-scale rmsNorm ok");
    checkParity(
        downloadFloats(gpu, grd, qwenHidden), downloadFloats(cpu, crd, qwenHidden), "qwen3.5-scale rmsNorm parity");

    constexpr std::size_t smLen = 256;
    std::vector<float> smX(smLen);
    for (std::size_t i = 0; i < smLen; ++i)
        smX[i] = std::sin(static_cast<float>(i) * 0.21F) * 4.0F;
    auto csx = uploadFloats(cpu, smX), csd = *cpu.allocate(smLen * sizeof(float));
    auto gsx = uploadFloats(gpu, smX), gsd = *gpu.allocate(smLen * sizeof(float));
    expect(cpu.softmax(csd, csx, smLen).has_value() && gpu.softmax(gsd, gsx, smLen).has_value(),
        "qwen3.5-scale softmax ok");
    checkParity(downloadFloats(gpu, gsd, smLen), downloadFloats(cpu, csd, smLen), "qwen3.5-scale softmax parity");

    // Qwen3.5-scale gatedDeltaNetStep parity: 32 heads, headDim = 128 (both out and state).
    constexpr std::size_t gdnHeads = 32;
    constexpr std::size_t gdnDim   = 128;
    std::vector<float> gdnS(gdnHeads * gdnDim * gdnDim);
    std::vector<float> gdnQ(gdnHeads * gdnDim), gdnK(gdnHeads * gdnDim), gdnV(gdnHeads * gdnDim);
    std::vector<float> gdnDec(gdnHeads), gdnBet(gdnHeads);
    for (std::size_t i = 0; i < gdnS.size(); ++i)
        gdnS[i] = 0.01F * std::sin(static_cast<float>(i) * 0.017F);
    for (std::size_t i = 0; i < gdnQ.size(); ++i) {
        gdnQ[i] = 0.1F * std::cos(static_cast<float>(i) * 0.09F);
        gdnK[i] = 0.1F * std::sin(static_cast<float>(i) * 0.11F);
        gdnV[i] = 0.2F * std::sin(static_cast<float>(i) * 0.07F + 0.3F);
    }
    for (std::size_t h = 0; h < gdnHeads; ++h) {
        gdnDec[h] = 0.85F + 0.004F * static_cast<float>(h);
        gdnBet[h] = 0.3F + 0.015F * static_cast<float>(h);
    }
    auto cgs = uploadFloats(cpu, gdnS), cgq2 = uploadFloats(cpu, gdnQ), cgk = uploadFloats(cpu, gdnK),
         cgv = uploadFloats(cpu, gdnV);
    auto cgd = uploadFloats(cpu, gdnDec), cgb = uploadFloats(cpu, gdnBet);
    auto cgo = *cpu.allocate(gdnQ.size() * sizeof(float));
    auto ggs = uploadFloats(gpu, gdnS), ggq2 = uploadFloats(gpu, gdnQ), ggk = uploadFloats(gpu, gdnK),
         ggv = uploadFloats(gpu, gdnV);
    auto ggd = uploadFloats(gpu, gdnDec), ggb = uploadFloats(gpu, gdnBet);
    auto ggo = *gpu.allocate(gdnQ.size() * sizeof(float));
    expect(cpu.gatedDeltaNetStep({ cgo, cgs, cgq2, cgk, cgv, cgd, cgb, gdnHeads, gdnDim }).has_value()
            && gpu.gatedDeltaNetStep({ ggo, ggs, ggq2, ggk, ggv, ggd, ggb, gdnHeads, gdnDim }).has_value(),
        "qwen3.5-scale gatedDeltaNetStep ok");
    checkParity(downloadFloats(gpu, ggo, gdnQ.size()), downloadFloats(cpu, cgo, gdnQ.size()),
        "qwen3.5-scale gatedDeltaNetStep out parity");
    checkParity(downloadFloats(gpu, ggs, gdnS.size()), downloadFloats(cpu, cgs, gdnS.size()),
        "qwen3.5-scale gatedDeltaNetStep state parity");

    // Multi-block quantized matVec parity: 8 rows x 2560 cols (10 super-blocks per row).
    constexpr std::size_t mvRows       = 8;
    constexpr std::size_t mvCols       = 2560;
    constexpr std::size_t blocksPerRow = mvCols / 256;
    std::vector<float> mvVec(mvCols);
    for (std::size_t i = 0; i < mvCols; ++i)
        mvVec[i] = 0.05F * std::sin(static_cast<float>(i) * 0.19F);
    auto cmv = uploadFloats(cpu, mvVec), gmv = uploadFloats(gpu, mvVec);
    auto cmvo = *cpu.allocate(mvRows * sizeof(float)), gmvo = *gpu.allocate(mvRows * sizeof(float));
    std::vector<gguf::BlockQ4K> q4Mat(mvRows * blocksPerRow, q4);
    std::vector<gguf::BlockQ5K> q5Mat(mvRows * blocksPerRow, q5);
    std::vector<gguf::BlockQ6K> q6Mat(mvRows * blocksPerRow, q6);
    auto cm4 = *cpu.allocate(q4Mat.size() * sizeof(gguf::BlockQ4K));
    auto gm4 = *gpu.allocate(q4Mat.size() * sizeof(gguf::BlockQ4K));
    auto cm5 = *cpu.allocate(q5Mat.size() * sizeof(gguf::BlockQ5K));
    auto gm5 = *gpu.allocate(q5Mat.size() * sizeof(gguf::BlockQ5K));
    auto cm6 = *cpu.allocate(q6Mat.size() * sizeof(gguf::BlockQ6K));
    auto gm6 = *gpu.allocate(q6Mat.size() * sizeof(gguf::BlockQ6K));
    expect(cpu.upload(cm4, std::as_bytes(std::span(q4Mat))).has_value()
            && gpu.upload(gm4, std::as_bytes(std::span(q4Mat))).has_value()
            && cpu.upload(cm5, std::as_bytes(std::span(q5Mat))).has_value()
            && gpu.upload(gm5, std::as_bytes(std::span(q5Mat))).has_value()
            && cpu.upload(cm6, std::as_bytes(std::span(q6Mat))).has_value()
            && gpu.upload(gm6, std::as_bytes(std::span(q6Mat))).has_value(),
        "upload multi-block quantized matrices");
    expect(cpu.matVecQ4K(cmvo, cm4, cmv, mvRows, mvCols).has_value()
            && gpu.matVecQ4K(gmvo, gm4, gmv, mvRows, mvCols).has_value(),
        "multi-block matVecQ4K ok");
    checkParity(downloadFloats(gpu, gmvo, mvRows), downloadFloats(cpu, cmvo, mvRows), "multi-block matVecQ4K parity");
    expect(cpu.matVecQ5K(cmvo, cm5, cmv, mvRows, mvCols).has_value()
            && gpu.matVecQ5K(gmvo, gm5, gmv, mvRows, mvCols).has_value(),
        "multi-block matVecQ5K ok");
    checkParity(downloadFloats(gpu, gmvo, mvRows), downloadFloats(cpu, cmvo, mvRows), "multi-block matVecQ5K parity");
    expect(cpu.matVecQ6K(cmvo, cm6, cmv, mvRows, mvCols).has_value()
            && gpu.matVecQ6K(gmvo, gm6, gmv, mvRows, mvCols).has_value(),
        "multi-block matVecQ6K ok");
    checkParity(downloadFloats(gpu, gmvo, mvRows), downloadFloats(cpu, cmvo, mvRows), "multi-block matVecQ6K parity");

    // On-device Qwen3.5 fusion/utility kernels parity at production dimensions.
    constexpr std::size_t qwenConvDim = 8192;
    constexpr std::size_t qwenConvK   = 4;
    constexpr std::size_t qwenKHeads  = 16;
    constexpr std::size_t qwenVHeads  = 32;
    constexpr std::size_t qwenSsmDim  = 128;

    // 1. splitInterleaved (16 x 256).
    std::vector<float> siSrc(qwenQHeads * qwenHeadDim * 2);
    for (std::size_t i = 0; i < siSrc.size(); ++i)
        siSrc[i] = std::sin(static_cast<float>(i) * 0.04F);
    auto csi = uploadFloats(cpu, siSrc), csi0 = *cpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float)),
         csi1 = *cpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float));
    auto gsi = uploadFloats(gpu, siSrc), gsi0 = *gpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float)),
         gsi1 = *gpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float));
    expect(cpu.splitInterleaved(csi0, csi1, csi, qwenQHeads, qwenHeadDim).has_value()
            && gpu.splitInterleaved(gsi0, gsi1, gsi, qwenQHeads, qwenHeadDim).has_value(),
        "splitInterleaved ok");
    checkParity(downloadFloats(gpu, gsi0, qwenQHeads * qwenHeadDim),
        downloadFloats(cpu, csi0, qwenQHeads * qwenHeadDim), "splitInterleaved first parity");
    checkParity(downloadFloats(gpu, gsi1, qwenQHeads * qwenHeadDim),
        downloadFloats(cpu, csi1, qwenQHeads * qwenHeadDim), "splitInterleaved second parity");

    // 2. headRmsNorm (16 x 256).
    std::vector<float> hrW(qwenHeadDim);
    for (std::size_t i = 0; i < qwenHeadDim; ++i)
        hrW[i] = 0.5F + 0.5F * std::cos(static_cast<float>(i) * 0.06F);
    auto chrw = uploadFloats(cpu, hrW), chrd = *cpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float));
    auto ghrw = uploadFloats(gpu, hrW), ghrd = *gpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float));
    expect(cpu.headRmsNorm({ chrd, csi0, chrw, qwenQHeads, qwenHeadDim, 1e-6F }).has_value()
            && gpu.headRmsNorm({ ghrd, gsi0, ghrw, qwenQHeads, qwenHeadDim, 1e-6F }).has_value(),
        "headRmsNorm ok");
    checkParity(downloadFloats(gpu, ghrd, qwenQHeads * qwenHeadDim),
        downloadFloats(cpu, chrd, qwenQHeads * qwenHeadDim), "headRmsNorm parity");

    // 3. sigmoidMul (16 x 256).
    auto csmd = *cpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float));
    auto gsmd = *gpu.allocate(qwenQHeads * qwenHeadDim * sizeof(float));
    expect(cpu.sigmoidMul(csmd, chrd, csi1, qwenQHeads * qwenHeadDim).has_value()
            && gpu.sigmoidMul(gsmd, ghrd, gsi1, qwenQHeads * qwenHeadDim).has_value(),
        "sigmoidMul ok");
    checkParity(downloadFloats(gpu, gsmd, qwenQHeads * qwenHeadDim),
        downloadFloats(cpu, csmd, qwenQHeads * qwenHeadDim), "sigmoidMul parity");

    // 4. kvCacheAppend (kvDim = 4 * 256 = 1024, pos = 3).
    constexpr std::size_t kvDim = qwenKVHeads * qwenHeadDim;
    std::vector<float> kCacheInit(8 * kvDim, 0.0F), vCacheInit(8 * kvDim, 0.0F);
    std::vector<float> kAppend(kvDim), vAppend(kvDim);
    for (std::size_t i = 0; i < kvDim; ++i) {
        kAppend[i] = std::sin(static_cast<float>(i) * 0.11F);
        vAppend[i] = std::cos(static_cast<float>(i) * 0.13F);
    }
    auto cka = uploadFloats(cpu, kCacheInit), cva = uploadFloats(cpu, vCacheInit), cks = uploadFloats(cpu, kAppend),
         cvs = uploadFloats(cpu, vAppend);
    auto gka = uploadFloats(gpu, kCacheInit), gva = uploadFloats(gpu, vCacheInit), gks = uploadFloats(gpu, kAppend),
         gvs = uploadFloats(gpu, vAppend);
    expect(cpu.kvCacheAppend({ cka, cva, cks, cvs, 3, kvDim }).has_value()
            && gpu.kvCacheAppend({ gka, gva, gks, gvs, 3, kvDim }).has_value(),
        "kvCacheAppend ok");
    checkParity(downloadFloats(gpu, gka, 8 * kvDim), downloadFloats(cpu, cka, 8 * kvDim), "kvCacheAppend k parity");
    checkParity(downloadFloats(gpu, gva, 8 * kvDim), downloadFloats(cpu, cva, 8 * kvDim), "kvCacheAppend v parity");

    // 5. causalConv1dSilu (8192 x 4).
    std::vector<float> ccState(qwenConvDim * (qwenConvK - 1));
    std::vector<float> ccIn(qwenConvDim);
    std::vector<float> ccW(qwenConvDim * qwenConvK);
    for (std::size_t i = 0; i < ccState.size(); ++i)
        ccState[i] = 0.1F * std::sin(static_cast<float>(i) * 0.02F);
    for (std::size_t i = 0; i < ccIn.size(); ++i)
        ccIn[i] = 0.2F * std::cos(static_cast<float>(i) * 0.03F);
    for (std::size_t i = 0; i < ccW.size(); ++i)
        ccW[i] = 0.3F * std::sin(static_cast<float>(i) * 0.01F + 0.2F);
    auto ccs = uploadFloats(cpu, ccState), cci = uploadFloats(cpu, ccIn), ccw = uploadFloats(cpu, ccW),
         cco = *cpu.allocate(qwenConvDim * sizeof(float));
    auto gcs = uploadFloats(gpu, ccState), gci = uploadFloats(gpu, ccIn), gcw = uploadFloats(gpu, ccW),
         gco = *gpu.allocate(qwenConvDim * sizeof(float));
    expect(cpu.causalConv1dSilu({ cco, ccs, cci, ccw, qwenConvDim, qwenConvK }).has_value()
            && gpu.causalConv1dSilu({ gco, gcs, gci, gcw, qwenConvDim, qwenConvK }).has_value(),
        "causalConv1dSilu ok");
    checkParity(
        downloadFloats(gpu, gco, qwenConvDim), downloadFloats(cpu, cco, qwenConvDim), "causalConv1dSilu out parity");
    checkParity(downloadFloats(gpu, gcs, ccState.size()), downloadFloats(cpu, ccs, ccState.size()),
        "causalConv1dSilu state parity");

    // 6. deltaNetPrepare (16 -> 32 x 128).
    std::vector<float> dpAlpha(qwenVHeads), dpBeta(qwenVHeads), dpDt(qwenVHeads), dpA(qwenVHeads);
    for (std::size_t h = 0; h < qwenVHeads; ++h) {
        dpAlpha[h] = 0.1F * static_cast<float>(h) - 1.5F;
        dpBeta[h]  = -0.5F + 0.05F * static_cast<float>(h);
        dpDt[h]    = 0.2F;
        dpA[h]     = -0.4F - 0.01F * static_cast<float>(h);
    }
    auto cal = uploadFloats(cpu, dpAlpha), cbr = uploadFloats(cpu, dpBeta), cdt = uploadFloats(cpu, dpDt),
         cssm  = uploadFloats(cpu, dpA);
    auto cdq   = *cpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float)),
         cdk   = *cpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float)),
         cdv   = *cpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float));
    auto cddec = *cpu.allocate(qwenVHeads * sizeof(float)), cdbet = *cpu.allocate(qwenVHeads * sizeof(float));
    auto gal = uploadFloats(gpu, dpAlpha), gbr = uploadFloats(gpu, dpBeta), gdt = uploadFloats(gpu, dpDt),
         gssm  = uploadFloats(gpu, dpA);
    auto gdq   = *gpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float)),
         gdk   = *gpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float)),
         gdv   = *gpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float));
    auto gddec = *gpu.allocate(qwenVHeads * sizeof(float)), gdbet = *gpu.allocate(qwenVHeads * sizeof(float));
    expect(cpu.deltaNetPrepare(
                  { cdq, cdk, cdv, cddec, cdbet, cco, cal, cbr, cdt, cssm, qwenKHeads, qwenVHeads, qwenSsmDim, 1e-6F })
                .has_value()
            && gpu
                .deltaNetPrepare({ gdq, gdk, gdv, gddec, gdbet, gco, gal, gbr, gdt, gssm, qwenKHeads, qwenVHeads,
                    qwenSsmDim, 1e-6F })
                .has_value(),
        "deltaNetPrepare ok");
    checkParity(downloadFloats(gpu, gdq, qwenVHeads * qwenSsmDim), downloadFloats(cpu, cdq, qwenVHeads * qwenSsmDim),
        "deltaNetPrepare q parity");
    checkParity(downloadFloats(gpu, gdk, qwenVHeads * qwenSsmDim), downloadFloats(cpu, cdk, qwenVHeads * qwenSsmDim),
        "deltaNetPrepare k parity");
    checkParity(downloadFloats(gpu, gdv, qwenVHeads * qwenSsmDim), downloadFloats(cpu, cdv, qwenVHeads * qwenSsmDim),
        "deltaNetPrepare v parity");
    checkParity(
        downloadFloats(gpu, gddec, qwenVHeads), downloadFloats(cpu, cddec, qwenVHeads), "deltaNetPrepare decay parity");
    checkParity(
        downloadFloats(gpu, gdbet, qwenVHeads), downloadFloats(cpu, cdbet, qwenVHeads), "deltaNetPrepare beta parity");

    // OCL-002-19. A second step consumes the packed history produced by the first.
    expect(cpu.causalConv1dSilu({ cco, ccs, cci, ccw, qwenConvDim, qwenConvK }).has_value()
            && gpu.causalConv1dSilu({ gco, gcs, gci, gcw, qwenConvDim, qwenConvK }).has_value(),
        "causal convolution second step");
    checkParity(
        downloadFloats(gpu, gco, qwenConvDim), downloadFloats(cpu, cco, qwenConvDim), "second convolution output");
    expect(downloadFloats(gpu, gcs, ccState.size()) == downloadFloats(cpu, ccs, ccState.size()),
        "second convolution history");

    // 7. gatedRmsNormSilu (32 x 128).
    std::vector<float> grnW(qwenSsmDim);
    for (std::size_t i = 0; i < qwenSsmDim; ++i)
        grnW[i] = 0.8F + 0.2F * std::sin(static_cast<float>(i) * 0.09F);
    auto cgrw = uploadFloats(cpu, grnW), cgrd = *cpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float));
    auto ggrw = uploadFloats(gpu, grnW), ggrd = *gpu.allocate(qwenVHeads * qwenSsmDim * sizeof(float));
    expect(cpu.gatedRmsNormSilu({ cgrd, cdq, cgrw, cdv, qwenVHeads, qwenSsmDim, 1e-6F }).has_value()
            && gpu.gatedRmsNormSilu({ ggrd, gdq, ggrw, gdv, qwenVHeads, qwenSsmDim, 1e-6F }).has_value(),
        "gatedRmsNormSilu ok");
    checkParity(downloadFloats(gpu, ggrd, qwenVHeads * qwenSsmDim), downloadFloats(cpu, cgrd, qwenVHeads * qwenSsmDim),
        "gatedRmsNormSilu parity");

    // 8. Phase A fused & on-device embedding kernels parity (24 kernels total).
    auto carx = uploadFloats(cpu, rnX), carr = uploadFloats(cpu, rnW), carn = *cpu.allocate(qwenHidden * sizeof(float));
    auto garx = uploadFloats(gpu, rnX), garr = uploadFloats(gpu, rnW), garn = *gpu.allocate(qwenHidden * sizeof(float));
    expect(cpu.addRmsNorm({ carn, carx, carr, crw, qwenHidden, 1e-6F }).has_value()
            && gpu.addRmsNorm({ garn, garx, garr, grw, qwenHidden, 1e-6F }).has_value(),
        "addRmsNorm ok");
    checkParity(
        downloadFloats(gpu, garx, qwenHidden), downloadFloats(cpu, carx, qwenHidden), "addRmsNorm residual parity");
    checkParity(downloadFloats(gpu, garn, qwenHidden), downloadFloats(cpu, carn, qwenHidden), "addRmsNorm norm parity");

    auto cfsg = *cpu.allocate(mvRows * sizeof(float)), gfsg = *gpu.allocate(mvRows * sizeof(float));
    expect(cpu.fusedSwiGluQ4K({ cfsg, cm4, cm4, cmv, mvRows, mvCols }).has_value()
            && gpu.fusedSwiGluQ4K({ gfsg, gm4, gm4, gmv, mvRows, mvCols }).has_value(),
        "fusedSwiGluQ4K ok");
    checkParity(downloadFloats(gpu, gfsg, mvRows), downloadFloats(cpu, cfsg, mvRows), "fusedSwiGluQ4K parity");

    auto cef = *cpu.allocate(4 * sizeof(float)), gef = *gpu.allocate(4 * sizeof(float));
    expect(cpu.embeddingLookupF32(cef, cm, 1, 2, 4).has_value() && gpu.embeddingLookupF32(gef, gm, 1, 2, 4).has_value(),
        "embeddingLookupF32 ok");
    checkParity(downloadFloats(gpu, gef, 4), downloadFloats(cpu, cef, 4), "embeddingLookupF32 parity");

    auto ceq = *cpu.allocate(mvCols * sizeof(float)), geq = *gpu.allocate(mvCols * sizeof(float));
    expect(cpu.embeddingLookupQ4K(ceq, cm4, 2, mvRows, mvCols).has_value()
            && gpu.embeddingLookupQ4K(geq, gm4, 2, mvRows, mvCols).has_value(),
        "embeddingLookupQ4K ok");
    checkParity(downloadFloats(gpu, geq, mvCols), downloadFloats(cpu, ceq, mvCols), "embeddingLookupQ4K parity");

    expect(cpu.embeddingLookupQ5K(ceq, cm5, 2, mvRows, mvCols).has_value()
            && gpu.embeddingLookupQ5K(geq, gm5, 2, mvRows, mvCols).has_value(),
        "embeddingLookupQ5K ok");
    checkParity(downloadFloats(gpu, geq, mvCols), downloadFloats(cpu, ceq, mvCols), "embeddingLookupQ5K parity");

    expect(cpu.embeddingLookupQ6K(ceq, cm6, 2, mvRows, mvCols).has_value()
            && gpu.embeddingLookupQ6K(geq, gm6, 2, mvRows, mvCols).has_value(),
        "embeddingLookupQ6K ok");
    checkParity(downloadFloats(gpu, geq, mvCols), downloadFloats(cpu, ceq, mvCols), "embeddingLookupQ6K parity");

    // 9. Phase B on-device argmax, filterLogitsAbove, and batched prefill GEMMs parity (44 kernels total).
    constexpr std::size_t amCount = 4096;
    std::vector<float> amVec(amCount);
    for (std::size_t i = 0; i < amCount; ++i)
        amVec[i] = std::sin(static_cast<float>(i) * 0.13F) * 5.0F;
    amVec[1337] = 12.5F;
    auto camx = uploadFloats(cpu, amVec), camv = *cpu.allocate(sizeof(float)),
         cami = *cpu.allocate(sizeof(std::uint32_t));
    auto gamx = uploadFloats(gpu, amVec), gamv = *gpu.allocate(sizeof(float)),
         gami = *gpu.allocate(sizeof(std::uint32_t));
    expect(cpu.argmax(camv, cami, camx, amCount).has_value() && gpu.argmax(gamv, gami, gamx, amCount).has_value(),
        "argmax ok");
    std::uint32_t cpuIdx = 0, gpuIdx = 0;
    expect(cpu.download(cami, std::as_writable_bytes(std::span(&cpuIdx, 1))).has_value()
            && gpu.download(gami, std::as_writable_bytes(std::span(&gpuIdx, 1))).has_value(),
        "download argmax idx");
    expect(cpuIdx == 1337U && gpuIdx == 1337U && approx(downloadFloats(gpu, gamv, 1)[0], 12.5F), "argmax parity");

    auto gfv = *gpu.allocate(64 * sizeof(float)), gfi = *gpu.allocate(64 * sizeof(std::uint32_t)),
         gfc = *gpu.allocate(sizeof(std::uint32_t));
    expect(gpu.filterLogitsAbove({ gfv, gfi, gfc, gamx, gamv, amCount, 1.0F, 64 }).has_value(), "filterLogitsAbove ok");
    std::uint32_t gfCount = 0;
    expect(gpu.download(gfc, std::as_writable_bytes(std::span(&gfCount, 1))).has_value() && gfCount == 1U,
        "filterLogitsAbove count parity");

    // Non-multiple tile size batch=37 for matMatF32 / Q4K / Q5K / Q6K (rows=8, cols=2560).
    constexpr std::size_t testBatch = 37;
    std::vector<float> bMat(testBatch * mvCols);
    for (std::size_t i = 0; i < bMat.size(); ++i)
        bMat[i] = 0.05F * std::cos(static_cast<float>(i) * 0.07F);
    auto cbm = uploadFloats(cpu, bMat), gbm = uploadFloats(gpu, bMat);
    auto cboB = *cpu.allocate(testBatch * mvRows * sizeof(float));
    auto gboB = *gpu.allocate(testBatch * mvRows * sizeof(float));

    auto checkMatMatParity = [&](const std::vector<float>& got, const std::vector<float>& ref, std::string_view label) {
        expect(got.size() == ref.size(), label);
        float maxRefAbs = 1.0F;
        for (float v : ref)
            maxRefAbs = std::max(maxRefAbs, std::abs(v));
        // FP16 WMMA inputs on amd/gfx1200 introduce ~1e-4 relative rounding error across K=2560 reductions.
        const float tol = (gpu.info().kernelProfile == "amd/gfx1200") ? std::max(1e-3F, 5e-4F * maxRefAbs) : 1e-3F;
        for (std::size_t i = 0; i < got.size(); ++i)
            expect(std::abs(got[i] - ref[i]) <= tol, label);
    };

    expect(cpu.matMatQ4K({ cboB, cm4, cbm, mvRows, mvCols, testBatch }).has_value()
            && gpu.matMatQ4K({ gboB, gm4, gbm, mvRows, mvCols, testBatch }).has_value(),
        "matMatQ4K ok");
    checkMatMatParity(downloadFloats(gpu, gboB, testBatch * mvRows), downloadFloats(cpu, cboB, testBatch * mvRows),
        "matMatQ4K batch=37 parity");

    expect(cpu.matMatQ5K({ cboB, cm5, cbm, mvRows, mvCols, testBatch }).has_value()
            && gpu.matMatQ5K({ gboB, gm5, gbm, mvRows, mvCols, testBatch }).has_value(),
        "matMatQ5K ok");
    checkMatMatParity(downloadFloats(gpu, gboB, testBatch * mvRows), downloadFloats(cpu, cboB, testBatch * mvRows),
        "matMatQ5K batch=37 parity");

    expect(cpu.matMatQ6K({ cboB, cm6, cbm, mvRows, mvCols, testBatch }).has_value()
            && gpu.matMatQ6K({ gboB, gm6, gbm, mvRows, mvCols, testBatch }).has_value(),
        "matMatQ6K ok");
    checkMatMatParity(downloadFloats(gpu, gboB, testBatch * mvRows), downloadFloats(cpu, cboB, testBatch * mvRows),
        "matMatQ6K batch=37 parity");

    std::vector<float> f32Mat(mvRows * 12, 0.1F);
    for (std::size_t i = 0; i < f32Mat.size(); ++i)
        f32Mat[i] = 0.2F * std::sin(static_cast<float>(i) * 0.17F);
    std::vector<float> f32In(testBatch * 12);
    for (std::size_t i = 0; i < f32In.size(); ++i)
        f32In[i] = 0.3F * std::cos(static_cast<float>(i) * 0.11F);
    auto cf32w = uploadFloats(cpu, f32Mat), cf32i = uploadFloats(cpu, f32In),
         cf32o = *cpu.allocate(testBatch * mvRows * sizeof(float));
    auto gf32w = uploadFloats(gpu, f32Mat), gf32i = uploadFloats(gpu, f32In),
         gf32o = *gpu.allocate(testBatch * mvRows * sizeof(float));
    expect(cpu.matMatF32({ cf32o, cf32w, cf32i, mvRows, 12, testBatch }).has_value()
            && gpu.matMatF32({ gf32o, gf32w, gf32i, mvRows, 12, testBatch }).has_value(),
        "matMatF32 ok");
    checkParity(downloadFloats(gpu, gf32o, testBatch * mvRows), downloadFloats(cpu, cf32o, testBatch * mvRows),
        "matMatF32 batch=37 parity");

    // Batched embedding lookup Q6_K + rmsNormBatch + addRmsNormBatch + causalConv1dSiluBatch + gqaAttentionBatch.
    std::vector<std::uint32_t> batchIds { 0U, 3U, 5U, 2U };
    auto ctid = *cpu.allocate(batchIds.size() * sizeof(std::uint32_t));
    auto gtid = *gpu.allocate(batchIds.size() * sizeof(std::uint32_t));
    expect(cpu.upload(ctid, std::as_bytes(std::span(batchIds))).has_value()
            && gpu.upload(gtid, std::as_bytes(std::span(batchIds))).has_value(),
        "upload batchIds");
    auto cembB = *cpu.allocate(4 * mvCols * sizeof(float)), gembB = *gpu.allocate(4 * mvCols * sizeof(float));
    expect(cpu.embeddingLookupBatchQ6K({ cembB, cm6, ctid, mvRows, mvCols, 4 }).has_value()
            && gpu.embeddingLookupBatchQ6K({ gembB, gm6, gtid, mvRows, mvCols, 4 }).has_value(),
        "embeddingLookupBatchQ6K ok");
    checkParity(downloadFloats(gpu, gembB, 4 * mvCols), downloadFloats(cpu, cembB, 4 * mvCols),
        "embeddingLookupBatchQ6K parity");

    // Batch causal GQA parity (batch=4, posStart=2, 16 Q, 4 KV, headDim=256).
    constexpr std::size_t gbBatch = 4;
    constexpr std::size_t gbPos   = 2;
    std::vector<float> gbQVec(gbBatch * qwenQHeads * qwenHeadDim);
    for (std::size_t i = 0; i < gbQVec.size(); ++i)
        gbQVec[i] = std::sin(static_cast<float>(i) * 0.05F);
    auto cgqB = uploadFloats(cpu, gbQVec), cgoB = *cpu.allocate(gbQVec.size() * sizeof(float));
    auto ggqB = uploadFloats(gpu, gbQVec), ggoB = *gpu.allocate(gbQVec.size() * sizeof(float));
    expect(
        cpu.gqaAttentionBatch({ cgoB, cgqB, cbk, cbv, qwenQHeads, qwenKVHeads, qwenHeadDim, gbPos, gbBatch, qwenScale })
                .has_value()
            && gpu
                .gqaAttentionBatch(
                    { ggoB, ggqB, gbk, gbv, qwenQHeads, qwenKVHeads, qwenHeadDim, gbPos, gbBatch, qwenScale })
                .has_value(),
        "gqaAttentionBatch ok");
    checkParity(
        downloadFloats(gpu, ggoB, gbQVec.size()), downloadFloats(cpu, cgoB, gbQVec.size()), "gqaAttentionBatch parity");

    // Batch causalConv1dSilu parity (batch=4, convDim=8192, k=4).
    std::vector<float> ccInB(gbBatch * qwenConvDim);
    for (std::size_t i = 0; i < ccInB.size(); ++i)
        ccInB[i] = 0.2F * std::sin(static_cast<float>(i) * 0.03F);
    auto ccsB = uploadFloats(cpu, ccState), cciB = uploadFloats(cpu, ccInB),
         ccoB = *cpu.allocate(ccInB.size() * sizeof(float));
    auto gcsB = uploadFloats(gpu, ccState), gciB = uploadFloats(gpu, ccInB),
         gcoB = *gpu.allocate(ccInB.size() * sizeof(float));
    expect(cpu.causalConv1dSiluBatch({ ccoB, ccsB, cciB, ccw, qwenConvDim, qwenConvK, gbBatch }).has_value()
            && gpu.causalConv1dSiluBatch({ gcoB, gcsB, gciB, gcw, qwenConvDim, qwenConvK, gbBatch }).has_value(),
        "causalConv1dSiluBatch ok");
    checkParity(downloadFloats(gpu, gcoB, ccInB.size()), downloadFloats(cpu, ccoB, ccInB.size()),
        "causalConv1dSiluBatch out parity");
    checkParity(downloadFloats(gpu, gcsB, ccState.size()), downloadFloats(cpu, ccsB, ccState.size()),
        "causalConv1dSiluBatch state parity");

    // 10. Split-K FlashDecoding parity at seqLen = 512 (16 Q heads, 4 KV heads, headDim = 256).
    constexpr std::size_t flashSeq = 512;
    std::vector<float> flK(flashSeq * qwenKVHeads * qwenHeadDim);
    std::vector<float> flV(flashSeq * qwenKVHeads * qwenHeadDim);
    for (std::size_t i = 0; i < flK.size(); ++i) {
        flK[i] = std::cos(static_cast<float>(i) * 0.031F);
        flV[i] = std::sin(static_cast<float>(i) * 0.023F + 0.4F);
    }
    auto cflK = uploadFloats(cpu, flK), cflV = uploadFloats(cpu, flV);
    auto gflK = uploadFloats(gpu, flK), gflV = uploadFloats(gpu, flV);
    expect(cpu.gqaAttention({ cbo, cbq, cflK, cflV, qwenQHeads, qwenKVHeads, qwenHeadDim, flashSeq, qwenScale })
                .has_value()
            && gpu.gqaAttention({ gbo, gbq, gflK, gflV, qwenQHeads, qwenKVHeads, qwenHeadDim, flashSeq, qwenScale })
                .has_value(),
        "split-k gqaAttention seq=512 ok");
    checkParity(downloadFloats(gpu, gbo, bigQ.size()), downloadFloats(cpu, cbo, bigQ.size()),
        "split-k gqaAttention seq=512 parity");

    // 11. copyBuffer, matVecQ80, matMatQ80, and Wave32 small-batch Q4_K/Q5_K/Q6_K parity (batch=2,3,4).
    const std::vector<float> zero8(8, 0.0F);
    auto gcpDst = uploadFloats(gpu, zero8);
    auto ccpDst = uploadFloats(cpu, zero8);
    expect(cpu.copyBuffer(ccpDst, cflK, 4 * sizeof(float), 2 * sizeof(float), 1 * sizeof(float)).has_value()
            && gpu.copyBuffer(gcpDst, gflK, 4 * sizeof(float), 2 * sizeof(float), 1 * sizeof(float)).has_value(),
        "copyBuffer ok");
    checkParity(downloadFloats(gpu, gcpDst, 8), downloadFloats(cpu, ccpDst, 8), "copyBuffer offset parity");

    constexpr std::size_t q8Rows = 8;
    constexpr std::size_t q8Cols = 256;
    std::vector<gguf::BlockQ80> q8Mat(q8Rows * (q8Cols / 32));
    for (std::size_t b = 0; b < q8Mat.size(); ++b) {
        q8Mat[b].d = (b % 2 == 0) ? 0x3800U : 0x3400U;
        for (std::size_t j = 0; j < 32; ++j)
            q8Mat[b].qs[j] = static_cast<std::int8_t>(static_cast<int>((b * 7 + j * 3) % 21) - 10);
    }
    auto cq8 = *cpu.allocate(q8Mat.size() * sizeof(gguf::BlockQ80));
    auto gq8 = *gpu.allocate(q8Mat.size() * sizeof(gguf::BlockQ80));
    expect(cpu.upload(cq8, std::as_bytes(std::span(q8Mat))).has_value()
            && gpu.upload(gq8, std::as_bytes(std::span(q8Mat))).has_value(),
        "upload Q8_0 matrix");
    std::vector<float> q8In(4 * q8Cols);
    for (std::size_t i = 0; i < q8In.size(); ++i)
        q8In[i] = 0.1F * std::sin(static_cast<float>(i) * 0.13F);
    auto cq8In = uploadFloats(cpu, q8In), gq8In = uploadFloats(gpu, q8In);
    auto cq8Out = *cpu.allocate(4 * q8Rows * sizeof(float)), gq8Out = *gpu.allocate(4 * q8Rows * sizeof(float));
    expect(cpu.matVecQ80(cq8Out, cq8, cq8In, q8Rows, q8Cols).has_value()
            && gpu.matVecQ80(gq8Out, gq8, gq8In, q8Rows, q8Cols).has_value(),
        "matVecQ80 ok");
    checkParity(downloadFloats(gpu, gq8Out, q8Rows), downloadFloats(cpu, cq8Out, q8Rows), "matVecQ80 parity");
    expect(cpu.matMatQ80({ cq8Out, cq8, cq8In, q8Rows, q8Cols, 3 }).has_value()
            && gpu.matMatQ80({ gq8Out, gq8, gq8In, q8Rows, q8Cols, 3 }).has_value(),
        "matMatQ80 batch=3 ok");
    checkParity(
        downloadFloats(gpu, gq8Out, 3 * q8Rows), downloadFloats(cpu, cq8Out, 3 * q8Rows), "matMatQ80 batch=3 parity");

    // OCL-003-23 and OCL-005-13. Exercise both endpoints with exact binary weights.
    const std::array<std::pair<std::size_t, std::size_t>, 3> projections { { { 8192, 2048 }, { 12288, 2048 },
        { 2048, 4096 } } };
    for (const auto [rows, cols] : projections) {
        const std::size_t blocks = cols / 32;
        std::vector<gguf::BlockQ80> matrix(rows * blocks);
        for (std::size_t row = 0; row < rows; ++row) {
            auto& first = matrix[row * blocks];
            auto& last  = matrix[(row + 1) * blocks - 1];
            first.d     = 0x3C00U;
            last.d      = 0x3C00U;
            first.qs[0] = static_cast<std::int8_t>(row % 128);
            last.qs[31] = static_cast<std::int8_t>(row / 128);
        }
        std::vector<float> input(cols, 1.0F);
        input.back()       = 128.0F;
        const auto packed  = std::as_bytes(std::span(matrix));
        const auto weights = *gpu.allocate(packed.size());
        const auto vector  = uploadFloats(gpu, input);
        const auto result  = *gpu.allocate(rows * sizeof(float));
        expect(gpu.upload(weights, packed).has_value(), "upload Q8_0 projection");
        expect(gpu.matVecQ80(result, weights, vector, rows, cols).has_value(), "Q8_0 projection");
        const auto output = downloadFloats(gpu, result, rows);
        for (std::size_t row = 0; row < rows; ++row)
            expect(approx(output[row], static_cast<float>(row), 0.0001F), "Q8_0 row ownership");
        const auto bounds = std::unexpected(compute::ErrorCode::OutOfBounds);
        expect(gpu.matVecQ80(gq8Out, weights, vector, rows, cols) == bounds, "short Q8_0 destination");
        expect(gpu.matVecQ80(result, gq8, vector, rows, cols) == bounds, "short Q8_0 weights");
        expect(gpu.matVecQ80(result, weights, gq8In, rows, cols) == bounds, "short Q8_0 input");
        (void)gpu.free(result);
        (void)gpu.free(vector);
        (void)gpu.free(weights);
    }

    std::vector<float> sbIn(4 * mvCols);
    for (std::size_t i = 0; i < sbIn.size(); ++i)
        sbIn[i] = 0.05F * std::cos(static_cast<float>(i) * 0.07F);
    auto csbIn = uploadFloats(cpu, sbIn), gsbIn = uploadFloats(gpu, sbIn);
    auto csbOut = *cpu.allocate(4 * mvRows * sizeof(float)), gsbOut = *gpu.allocate(4 * mvRows * sizeof(float));
    for (std::size_t sbBatch : { std::size_t { 2 }, std::size_t { 3 }, std::size_t { 4 } }) {
        expect(cpu.matMatQ4K({ csbOut, cm4, csbIn, mvRows, mvCols, sbBatch }).has_value()
                && gpu.matMatQ4K({ gsbOut, gm4, gsbIn, mvRows, mvCols, sbBatch }).has_value(),
            "small-batch matMatQ4K ok");
        checkParity(downloadFloats(gpu, gsbOut, sbBatch * mvRows), downloadFloats(cpu, csbOut, sbBatch * mvRows),
            "small-batch matMatQ4K parity");
        expect(cpu.matMatQ5K({ csbOut, cm5, csbIn, mvRows, mvCols, sbBatch }).has_value()
                && gpu.matMatQ5K({ gsbOut, gm5, gsbIn, mvRows, mvCols, sbBatch }).has_value(),
            "small-batch matMatQ5K ok");
        checkParity(downloadFloats(gpu, gsbOut, sbBatch * mvRows), downloadFloats(cpu, csbOut, sbBatch * mvRows),
            "small-batch matMatQ5K parity");
        expect(cpu.matMatQ6K({ csbOut, cm6, csbIn, mvRows, mvCols, sbBatch }).has_value()
                && gpu.matMatQ6K({ gsbOut, gm6, gsbIn, mvRows, mvCols, sbBatch }).has_value(),
            "small-batch matMatQ6K ok");
        checkParity(downloadFloats(gpu, gsbOut, sbBatch * mvRows), downloadFloats(cpu, csbOut, sbBatch * mvRows),
            "small-batch matMatQ6K parity");
    }

    for (auto id : { ga, gb, gw, gd, gp, gpDst, gm, go2, gq4, gq5, gv, go1, gq6, gs, gq, gk, gv2, gdec, gbet, ggq, gkc,
             gvc, gbq, gbk, gbv, gbo, grx, grw, grd, gsx, gsd, ggs, ggq2, ggk, ggv, ggd, ggb, ggo, gmv, gmvo, gm4, gm5,
             gm6, gsi, gsi0, gsi1, ghrw, ghrd, gsmd, gka, gva, gks, gvs, gcs, gci, gcw, gco, gal, gbr, gdt, gssm, gdq,
             gdk, gdv, gddec, gdbet, ggrw, ggrd, garx, garr, garn, gfsg, gef, geq, gamx, gamv, gami, gfv, gfi, gfc, gbm,
             gboB, gf32w, gf32i, gf32o, gtid, gembB, ggqB, ggoB, gcsB, gciB, gcoB, gflK, gflV, gcpDst, gq8, gq8In,
             gq8Out, gsbIn, gsbOut })
        expect(gpu.free(id).has_value(), "free gpu buffer");

    // Quantized active KV cache parity (F32, F16, Q8_0, Q4_0) at headDim = 64 and 256 (seqLen = 140 exercises Split-K).
    for (std::size_t hd : { std::size_t { 64 }, std::size_t { 256 } }) {
        constexpr std::size_t nqh      = 4;
        constexpr std::size_t nkvh     = 2;
        constexpr std::size_t seqLen   = 140;
        constexpr std::size_t qBatch   = 3;
        constexpr std::size_t posStart = seqLen - qBatch;
        const std::size_t kvDim        = nkvh * hd;
        const float attnScale          = 1.0F / std::sqrt(static_cast<float>(hd));

        std::vector<float> kSrc(seqLen * kvDim);
        std::vector<float> vSrc(seqLen * kvDim);
        std::vector<float> qSrc(qBatch * nqh * hd);
        for (std::size_t i = 0; i < kSrc.size(); ++i)
            kSrc[i] = std::sin(static_cast<float>(i) * 0.11F) * 0.7F;
        for (std::size_t i = 0; i < vSrc.size(); ++i)
            vSrc[i] = std::cos(static_cast<float>(i) * 0.13F) * 0.5F;
        for (std::size_t i = 0; i < qSrc.size(); ++i)
            qSrc[i] = std::sin(static_cast<float>(i) * 0.19F + 0.3F) * 0.6F;

        auto ckS = uploadFloats(cpu, kSrc), cvS = uploadFloats(cpu, vSrc), cqS = uploadFloats(cpu, qSrc);
        auto gkS = uploadFloats(gpu, kSrc), gvS = uploadFloats(gpu, vSrc), gqS = uploadFloats(gpu, qSrc);

        constexpr std::array<compute::KvCacheType, 4> kvTypes { compute::KvCacheType::F32, compute::KvCacheType::F16,
            compute::KvCacheType::Q8_0, compute::KvCacheType::Q4_0 };
        for (compute::KvCacheType kt : kvTypes) {
            const std::size_t rowBytes = compute::kvCacheRowBytes(kt, kvDim);
            auto ckC = *cpu.allocate(seqLen * rowBytes), cvC = *cpu.allocate(seqLen * rowBytes);
            auto gkC = *gpu.allocate(seqLen * rowBytes), gvC = *gpu.allocate(seqLen * rowBytes);
            auto co1 = *cpu.allocate(nqh * hd * sizeof(float)), go1q = *gpu.allocate(nqh * hd * sizeof(float));
            auto coB  = *cpu.allocate(qBatch * nqh * hd * sizeof(float)),
                 goBq = *gpu.allocate(qBatch * nqh * hd * sizeof(float));

            expect(cpu.kvCacheAppendBatch({ ckC, cvC, ckS, cvS, 0, kvDim, seqLen - 1, kt }).has_value()
                    && gpu.kvCacheAppendBatch({ gkC, gvC, gkS, gvS, 0, kvDim, seqLen - 1, kt }).has_value(),
                "quant kvCacheAppendBatch parity exec");
            auto ckLast = *cpu.allocate(kvDim * sizeof(float)), cvLast = *cpu.allocate(kvDim * sizeof(float));
            auto gkLast = *gpu.allocate(kvDim * sizeof(float)), gvLast = *gpu.allocate(kvDim * sizeof(float));
            const auto kLastSpan = std::as_bytes(std::span(kSrc.data() + (seqLen - 1) * kvDim, kvDim));
            const auto vLastSpan = std::as_bytes(std::span(vSrc.data() + (seqLen - 1) * kvDim, kvDim));
            expect(cpu.upload(ckLast, kLastSpan).has_value() && cpu.upload(cvLast, vLastSpan).has_value()
                    && gpu.upload(gkLast, kLastSpan).has_value() && gpu.upload(gvLast, vLastSpan).has_value(),
                "quant kvCacheAppend last upload");
            expect(cpu.kvCacheAppend({ ckC, cvC, ckLast, cvLast, seqLen - 1, kvDim, kt }).has_value()
                    && gpu.kvCacheAppend({ gkC, gvC, gkLast, gvLast, seqLen - 1, kvDim, kt }).has_value(),
                "quant kvCacheAppend parity exec");

            expect(cpu.gqaAttention({ co1, cqS, ckC, cvC, nqh, nkvh, hd, seqLen, attnScale, kt }).has_value()
                    && gpu.gqaAttention({ go1q, gqS, gkC, gvC, nqh, nkvh, hd, seqLen, attnScale, kt }).has_value(),
                "quant gqaAttention parity exec");
            expect(cpu.gqaAttentionBatch({ coB, cqS, ckC, cvC, nqh, nkvh, hd, posStart, qBatch, attnScale, kt })
                        .has_value()
                    && gpu.gqaAttentionBatch({ goBq, gqS, gkC, gvC, nqh, nkvh, hd, posStart, qBatch, attnScale, kt })
                        .has_value(),
                "quant gqaAttentionBatch parity exec");

            // Allow slight Q4_0 tie-breaking difference on +/- 0.5 rounding boundary between GPU and CPU.
            const float tol = (kt == compute::KvCacheType::Q4_0) ? 1.5e-2F : 1.5e-3F;
            const auto got1 = downloadFloats(gpu, go1q, nqh * hd);
            const auto ref1 = downloadFloats(cpu, co1, nqh * hd);
            for (std::size_t i = 0; i < ref1.size(); ++i)
                expect(std::fabs(got1[i] - ref1[i]) <= tol, "quant gqaAttention GPU-vs-CPU parity");
            const auto gotB = downloadFloats(gpu, goBq, qBatch * nqh * hd);
            const auto refB = downloadFloats(cpu, coB, qBatch * nqh * hd);
            for (std::size_t i = 0; i < refB.size(); ++i)
                expect(std::fabs(gotB[i] - refB[i]) <= tol, "quant gqaAttentionBatch GPU-vs-CPU parity");

            for (auto id : { ckC, cvC, co1, coB, ckLast, cvLast })
                (void)cpu.free(id);
            for (auto id : { gkC, gvC, go1q, goBq, gkLast, gvLast })
                (void)gpu.free(id);
        }

        for (auto id : { ckS, cvS, cqS })
            (void)cpu.free(id);
        for (auto id : { gkS, gvS, gqS })
            (void)gpu.free(id);
    }

    // Multi-tile non-aligned WMMA parity (rows=73, cols=512, batch=69) and register-resident DeltaNet batch (heads=4,
    // dim=128, batch=17).
    {
        constexpr std::size_t wmRows  = 73;
        constexpr std::size_t wmCols  = 512;
        constexpr std::size_t wmBatch = 69;
        constexpr std::size_t wmBpr   = wmCols / 256;

        std::vector<float> wmIn(wmBatch * wmCols);
        for (std::size_t i = 0; i < wmIn.size(); ++i)
            wmIn[i] = 0.05F * std::cos(static_cast<float>(i) * 0.031F);

        std::vector<gguf::BlockQ4K> wq4(wmRows * wmBpr);
        std::vector<gguf::BlockQ5K> wq5(wmRows * wmBpr);
        std::vector<gguf::BlockQ6K> wq6(wmRows * wmBpr);
        for (std::size_t r = 0; r < wmRows; ++r) {
            for (std::size_t blk = 0; blk < wmBpr; ++blk) {
                const std::size_t idx = r * wmBpr + blk;
                wq4[idx].d            = 0x3800U; // 0.5
                wq4[idx].dmin         = 0x3400U; // 0.25
                for (std::size_t s = 0; s < 12; ++s)
                    wq4[idx].scales[s] = static_cast<std::uint8_t>(((r + blk + s) & 7U) + 1U);
                for (std::size_t q = 0; q < 128; ++q)
                    wq4[idx].qs[q] = static_cast<std::uint8_t>(((r * 3U + q * 5U + blk) & 0xFFU));

                wq5[idx].d    = 0x3800U;
                wq5[idx].dmin = 0x3400U;
                for (std::size_t s = 0; s < 12; ++s)
                    wq5[idx].scales[s] = static_cast<std::uint8_t>(((r + blk + s) & 7U) + 1U);
                for (std::size_t q = 0; q < 32; ++q)
                    wq5[idx].qh[q] = static_cast<std::uint8_t>((r * 7U + q * 11U + blk) & 0xFFU);
                for (std::size_t q = 0; q < 128; ++q)
                    wq5[idx].qs[q] = static_cast<std::uint8_t>((r * 13U + q * 3U + blk) & 0xFFU);

                wq6[idx].d = 0x3000U; // 0.125
                for (std::size_t s = 0; s < 16; ++s)
                    wq6[idx].scales[s] = static_cast<std::int8_t>(static_cast<int>((r + blk + s) % 9U) - 4);
                for (std::size_t q = 0; q < 128; ++q)
                    wq6[idx].ql[q] = static_cast<std::uint8_t>((r * 5U + q * 7U + blk) & 0xFFU);
                for (std::size_t q = 0; q < 64; ++q)
                    wq6[idx].qh[q] = static_cast<std::uint8_t>((r * 11U + q * 9U + blk) & 0xFFU);
            }
        }

        auto cIn = uploadFloats(cpu, wmIn), gIn = uploadFloats(gpu, wmIn);
        auto cOut = *cpu.allocate(wmBatch * wmRows * sizeof(float));
        auto gOut = *gpu.allocate(wmBatch * wmRows * sizeof(float));
        auto cw4  = *cpu.allocate(wq4.size() * sizeof(gguf::BlockQ4K)),
             gw4  = *gpu.allocate(wq4.size() * sizeof(gguf::BlockQ4K));
        auto cw5  = *cpu.allocate(wq5.size() * sizeof(gguf::BlockQ5K)),
             gw5  = *gpu.allocate(wq5.size() * sizeof(gguf::BlockQ5K));
        auto cw6  = *cpu.allocate(wq6.size() * sizeof(gguf::BlockQ6K)),
             gw6  = *gpu.allocate(wq6.size() * sizeof(gguf::BlockQ6K));
        expect(cpu.upload(cw4, std::as_bytes(std::span(wq4))).has_value()
                && gpu.upload(gw4, std::as_bytes(std::span(wq4))).has_value()
                && cpu.upload(cw5, std::as_bytes(std::span(wq5))).has_value()
                && gpu.upload(gw5, std::as_bytes(std::span(wq5))).has_value()
                && cpu.upload(cw6, std::as_bytes(std::span(wq6))).has_value()
                && gpu.upload(gw6, std::as_bytes(std::span(wq6))).has_value(),
            "upload multi-tile WMMA quantized matrices");

        auto checkWmmaParity
            = [&](const std::vector<float>& got, const std::vector<float>& ref, std::string_view label) {
                  expect(got.size() == ref.size(), label);
                  float maxRefAbs = 1.0F;
                  for (float v : ref)
                      maxRefAbs = std::max(maxRefAbs, std::abs(v));
                  const float tol = std::max(1e-3F, 5e-4F * maxRefAbs);
                  for (std::size_t i = 0; i < got.size(); ++i) {
                      if (std::abs(got[i] - ref[i]) > tol) {
                          std::cerr << label << " idx=" << i << " got=" << got[i] << " ref=" << ref[i]
                                    << " diff=" << std::abs(got[i] - ref[i]) << " tol=" << tol << '\n';
                          expect(false, label);
                      }
                  }
              };

        expect(cpu.matMatQ4K({ cOut, cw4, cIn, wmRows, wmCols, wmBatch }).has_value()
                && gpu.matMatQ4K({ gOut, gw4, gIn, wmRows, wmCols, wmBatch }).has_value(),
            "multi-tile matMatQ4K ok");
        checkWmmaParity(downloadFloats(gpu, gOut, wmBatch * wmRows), downloadFloats(cpu, cOut, wmBatch * wmRows),
            "multi-tile matMatQ4K parity");

        expect(cpu.matMatQ5K({ cOut, cw5, cIn, wmRows, wmCols, wmBatch }).has_value()
                && gpu.matMatQ5K({ gOut, gw5, gIn, wmRows, wmCols, wmBatch }).has_value(),
            "multi-tile matMatQ5K ok");
        checkWmmaParity(downloadFloats(gpu, gOut, wmBatch * wmRows), downloadFloats(cpu, cOut, wmBatch * wmRows),
            "multi-tile matMatQ5K parity");

        expect(cpu.matMatQ6K({ cOut, cw6, cIn, wmRows, wmCols, wmBatch }).has_value()
                && gpu.matMatQ6K({ gOut, gw6, gIn, wmRows, wmCols, wmBatch }).has_value(),
            "multi-tile matMatQ6K ok");
        checkWmmaParity(downloadFloats(gpu, gOut, wmBatch * wmRows), downloadFloats(cpu, cOut, wmBatch * wmRows),
            "multi-tile matMatQ6K parity");

        std::vector<gguf::BlockQ80> wq8(wmRows * (wmCols / 32));
        for (std::size_t r = 0; r < wmRows; ++r) {
            for (std::size_t blk = 0; blk < wmCols / 32; ++blk) {
                const std::size_t idx = r * (wmCols / 32) + blk;
                wq8[idx].d            = 0x3000U; // 0.125
                for (std::size_t q = 0; q < 32; ++q)
                    wq8[idx].qs[q]
                        = static_cast<std::int8_t>(static_cast<int>((r * 3U + blk * 7U + q * 5U) % 29U) - 14);
            }
        }
        auto cw8 = *cpu.allocate(wq8.size() * sizeof(gguf::BlockQ80)),
             gw8 = *gpu.allocate(wq8.size() * sizeof(gguf::BlockQ80));
        expect(cpu.upload(cw8, std::as_bytes(std::span(wq8))).has_value()
                && gpu.upload(gw8, std::as_bytes(std::span(wq8))).has_value(),
            "upload multi-tile WMMA Q8_0 matrix");
        expect(cpu.matMatQ80({ cOut, cw8, cIn, wmRows, wmCols, wmBatch }).has_value()
                && gpu.matMatQ80({ gOut, gw8, gIn, wmRows, wmCols, wmBatch }).has_value(),
            "multi-tile matMatQ80 ok");
        checkWmmaParity(downloadFloats(gpu, gOut, wmBatch * wmRows), downloadFloats(cpu, cOut, wmBatch * wmRows),
            "multi-tile matMatQ80 parity");
        (void)cpu.free(cw8);
        (void)gpu.free(gw8);

        for (auto id : { cIn, cOut, cw4, cw5, cw6 })
            (void)cpu.free(id);
        for (auto id : { gIn, gOut, gw4, gw5, gw6 })
            (void)gpu.free(id);

        constexpr std::size_t dnHeads = 4;
        constexpr std::size_t dnDim   = 128;
        constexpr std::size_t dnBatch = 17;
        std::vector<float> dnS(dnHeads * dnDim * dnDim);
        std::vector<float> dnQ(dnBatch * dnHeads * dnDim);
        std::vector<float> dnK(dnBatch * dnHeads * dnDim);
        std::vector<float> dnV(dnBatch * dnHeads * dnDim);
        std::vector<float> dnDec(dnBatch * dnHeads);
        std::vector<float> dnBet(dnBatch * dnHeads);
        for (std::size_t i = 0; i < dnS.size(); ++i)
            dnS[i] = 0.02F * std::sin(static_cast<float>(i) * 0.017F);
        for (std::size_t i = 0; i < dnQ.size(); ++i) {
            dnQ[i] = 0.05F * std::sin(static_cast<float>(i) * 0.071F);
            dnK[i] = 0.05F * std::cos(static_cast<float>(i) * 0.053F);
            dnV[i] = 0.10F * std::sin(static_cast<float>(i) * 0.029F + 0.4F);
        }
        for (std::size_t i = 0; i < dnDec.size(); ++i) {
            dnDec[i] = 0.85F + 0.1F * std::sin(static_cast<float>(i) * 0.3F);
            dnBet[i] = 0.25F + 0.2F * std::cos(static_cast<float>(i) * 0.5F);
        }
        auto cdS = uploadFloats(cpu, dnS), cdQ = uploadFloats(cpu, dnQ), cdK = uploadFloats(cpu, dnK),
             cdV = uploadFloats(cpu, dnV);
        auto cdD = uploadFloats(cpu, dnDec), cdB = uploadFloats(cpu, dnBet),
             cdO = *cpu.allocate(dnQ.size() * sizeof(float));
        auto gdS = uploadFloats(gpu, dnS), gdQ = uploadFloats(gpu, dnQ), gdK = uploadFloats(gpu, dnK),
             gdV = uploadFloats(gpu, dnV);
        auto gdD = uploadFloats(gpu, dnDec), gdB = uploadFloats(gpu, dnBet),
             gdO = *gpu.allocate(dnQ.size() * sizeof(float));

        expect(cpu.gatedDeltaNetBatch({ cdO, cdS, cdQ, cdK, cdV, cdD, cdB, dnHeads, dnDim, dnBatch }).has_value()
                && gpu.gatedDeltaNetBatch({ gdO, gdS, gdQ, gdK, gdV, gdD, gdB, dnHeads, dnDim, dnBatch }).has_value(),
            "prod-dim gatedDeltaNetBatch ok");
        checkParity(downloadFloats(gpu, gdO, dnQ.size()), downloadFloats(cpu, cdO, dnQ.size()),
            "prod-dim gatedDeltaNetBatch out parity");
        checkParity(downloadFloats(gpu, gdS, dnS.size()), downloadFloats(cpu, cdS, dnS.size()),
            "prod-dim gatedDeltaNetBatch state parity");

        for (auto id : { cdS, cdQ, cdK, cdV, cdD, cdB, cdO })
            (void)cpu.free(id);
        for (auto id : { gdS, gdQ, gdK, gdV, gdD, gdB, gdO })
            (void)gpu.free(id);

        // Multi-chunk WY Gated DeltaNet parity (batch=53, non-multiple of 16, including decay == 0 edge case).
        constexpr std::size_t wyHeads = 4;
        constexpr std::size_t wyDim   = 128;
        constexpr std::size_t wyBatch = 53;
        std::vector<float> wyS(wyHeads * wyDim * wyDim);
        std::vector<float> wyQ(wyBatch * wyHeads * wyDim);
        std::vector<float> wyK(wyBatch * wyHeads * wyDim);
        std::vector<float> wyV(wyBatch * wyHeads * wyDim);
        std::vector<float> wyDec(wyBatch * wyHeads);
        std::vector<float> wyBet(wyBatch * wyHeads);
        for (std::size_t i = 0; i < wyS.size(); ++i)
            wyS[i] = 0.02F * std::sin(static_cast<float>(i) * 0.013F);
        for (std::size_t i = 0; i < wyQ.size(); ++i) {
            wyQ[i] = 0.05F * std::sin(static_cast<float>(i) * 0.041F);
            wyK[i] = 0.05F * std::cos(static_cast<float>(i) * 0.037F);
            wyV[i] = 0.08F * std::sin(static_cast<float>(i) * 0.023F + 0.3F);
        }
        for (std::size_t i = 0; i < wyDec.size(); ++i) {
            wyDec[i] = (i == 17U * wyHeads + 1U) ? 0.0F : (0.85F + 0.1F * std::sin(static_cast<float>(i) * 0.27F));
            wyBet[i] = 0.25F + 0.2F * std::cos(static_cast<float>(i) * 0.43F);
        }
        auto cwS = uploadFloats(cpu, wyS), cwQ = uploadFloats(cpu, wyQ), cwK = uploadFloats(cpu, wyK),
             cwV = uploadFloats(cpu, wyV);
        auto cwD = uploadFloats(cpu, wyDec), cwB = uploadFloats(cpu, wyBet),
             cwO = *cpu.allocate(wyQ.size() * sizeof(float));
        auto gwS = uploadFloats(gpu, wyS), gwQ = uploadFloats(gpu, wyQ), gwK = uploadFloats(gpu, wyK),
             gwV = uploadFloats(gpu, wyV);
        auto gwD = uploadFloats(gpu, wyDec), gwB = uploadFloats(gpu, wyBet),
             gwO = *gpu.allocate(wyQ.size() * sizeof(float));
        expect(cpu.gatedDeltaNetBatch({ cwO, cwS, cwQ, cwK, cwV, cwD, cwB, wyHeads, wyDim, wyBatch }).has_value()
                && gpu.gatedDeltaNetBatch({ gwO, gwS, gwQ, gwK, gwV, gwD, gwB, wyHeads, wyDim, wyBatch }).has_value(),
            "WY chunk16 gatedDeltaNetBatch batch=53 ok");
        checkParity(downloadFloats(gpu, gwO, wyQ.size()), downloadFloats(cpu, cwO, wyQ.size()),
            "WY chunk16 batch=53 out parity", 2e-3F);
        checkParity(downloadFloats(gpu, gwS, wyS.size()), downloadFloats(cpu, cwS, wyS.size()),
            "WY chunk16 batch=53 state parity", 2e-3F);
        for (auto id : { cwS, cwQ, cwK, cwV, cwD, cwB, cwO })
            (void)cpu.free(id);
        for (auto id : { gwS, gwQ, gwK, gwV, gwD, gwB, gwO })
            (void)gpu.free(id);

        // Tiled FlashAttention-2 WMMA prefill (headDim=256, batch=37, posStart=29) across F32/F16/Q8_0/Q4_0 KV.
        constexpr std::size_t faQHeads   = 16;
        constexpr std::size_t faKVHeads  = 2;
        constexpr std::size_t faHeadDim  = 256;
        constexpr std::size_t faPosStart = 29;
        constexpr std::size_t faBatch    = 37;
        constexpr std::size_t faSeq      = faPosStart + faBatch;
        constexpr std::size_t faKvDim    = faKVHeads * faHeadDim;
        const float faScale              = 1.0F / std::sqrt(static_cast<float>(faHeadDim));
        std::vector<float> faK(faSeq * faKvDim), faV(faSeq * faKvDim), faQ(faBatch * faQHeads * faHeadDim);
        for (std::size_t i = 0; i < faK.size(); ++i) {
            faK[i] = 0.4F * std::sin(static_cast<float>(i) * 0.019F);
            faV[i] = 0.4F * std::cos(static_cast<float>(i) * 0.023F + 0.2F);
        }
        for (std::size_t i = 0; i < faQ.size(); ++i)
            faQ[i] = 0.4F * std::sin(static_cast<float>(i) * 0.017F + 0.5F);
        auto cfaK = uploadFloats(cpu, faK), cfaV = uploadFloats(cpu, faV), cfaQ = uploadFloats(cpu, faQ);
        auto gfaK = uploadFloats(gpu, faK), gfaV = uploadFloats(gpu, faV), gfaQ = uploadFloats(gpu, faQ);
        for (const auto kt : { compute::KvCacheType::F32, compute::KvCacheType::F16, compute::KvCacheType::Q8_0,
                 compute::KvCacheType::Q4_0 }) {
            const std::size_t rb = compute::kvCacheRowBytes(kt, faKvDim);
            auto ckcF = *cpu.allocate(faSeq * rb), cvcF = *cpu.allocate(faSeq * rb);
            auto gkcF = *gpu.allocate(faSeq * rb), gvcF = *gpu.allocate(faSeq * rb);
            auto cfo = *cpu.allocate(faQ.size() * sizeof(float)), gfo = *gpu.allocate(faQ.size() * sizeof(float));
            expect(cpu.kvCacheAppendBatch({ ckcF, cvcF, cfaK, cfaV, 0, faKvDim, faSeq, kt }).has_value()
                    && gpu.kvCacheAppendBatch({ gkcF, gvcF, gfaK, gfaV, 0, faKvDim, faSeq, kt }).has_value(),
                "flash_wmma_256 kv append ok");
            expect(cpu.gqaAttentionBatch(
                          { cfo, cfaQ, ckcF, cvcF, faQHeads, faKVHeads, faHeadDim, faPosStart, faBatch, faScale, kt })
                        .has_value()
                    && gpu
                        .gqaAttentionBatch(
                            { gfo, gfaQ, gkcF, gvcF, faQHeads, faKVHeads, faHeadDim, faPosStart, faBatch, faScale, kt })
                        .has_value(),
                "flash_wmma_256 batch=37 ok");
            const float tol = (kt == compute::KvCacheType::Q4_0) ? 1.5e-2F : 2.5e-3F;
            checkParity(downloadFloats(gpu, gfo, faQ.size()), downloadFloats(cpu, cfo, faQ.size()),
                "flash_wmma_256 batch=37 parity", tol);
            for (auto id : { ckcF, cvcF, cfo })
                (void)cpu.free(id);
            for (auto id : { gkcF, gvcF, gfo })
                (void)gpu.free(id);
        }
        for (auto id : { cfaK, cfaV, cfaQ })
            (void)cpu.free(id);
        for (auto id : { gfaK, gfaV, gfaQ })
            (void)gpu.free(id);

        // Wave32 ds_bpermute GQA-grouped Split-K decode attention parity (groupSize=8, seqLen=2048 & 8192).
        for (const std::size_t decSeq : { std::size_t { 2048 }, std::size_t { 8192 } }) {
            std::vector<float> dk(decSeq * faKvDim), dv(decSeq * faKvDim), dq(faQHeads * faHeadDim);
            for (std::size_t i = 0; i < dk.size(); ++i) {
                dk[i] = 0.35F * std::cos(static_cast<float>(i) * 0.011F);
                dv[i] = 0.35F * std::sin(static_cast<float>(i) * 0.013F + 0.1F);
            }
            for (std::size_t i = 0; i < dq.size(); ++i)
                dq[i] = 0.35F * std::sin(static_cast<float>(i) * 0.029F);
            auto cdk = uploadFloats(cpu, dk), cdv = uploadFloats(cpu, dv), cdq = uploadFloats(cpu, dq);
            auto gdk = uploadFloats(gpu, dk), gdv = uploadFloats(gpu, dv), gdq = uploadFloats(gpu, dq);
            const std::size_t rb = compute::kvCacheRowBytes(compute::KvCacheType::F16, faKvDim);
            auto ckcD = *cpu.allocate(decSeq * rb), cvcD = *cpu.allocate(decSeq * rb);
            auto gkcD = *gpu.allocate(decSeq * rb), gvcD = *gpu.allocate(decSeq * rb);
            auto cdo = *cpu.allocate(dq.size() * sizeof(float)), gdo = *gpu.allocate(dq.size() * sizeof(float));
            expect(cpu.kvCacheAppendBatch({ ckcD, cvcD, cdk, cdv, 0, faKvDim, decSeq, compute::KvCacheType::F16 })
                        .has_value()
                    && gpu.kvCacheAppendBatch({ gkcD, gvcD, gdk, gdv, 0, faKvDim, decSeq, compute::KvCacheType::F16 })
                        .has_value(),
                "wave32 split-k kv append ok");
            expect(cpu.gqaAttention({ cdo, cdq, ckcD, cvcD, faQHeads, faKVHeads, faHeadDim, decSeq, faScale,
                                        compute::KvCacheType::F16 })
                        .has_value()
                    && gpu
                        .gqaAttention({ gdo, gdq, gkcD, gvcD, faQHeads, faKVHeads, faHeadDim, decSeq, faScale,
                            compute::KvCacheType::F16 })
                        .has_value(),
                "wave32 split-k gqaAttention ok");
            checkParity(downloadFloats(gpu, gdo, dq.size()), downloadFloats(cpu, cdo, dq.size()),
                "wave32 split-k gqaAttention parity", 1.5e-3F);
            for (auto id : { cdk, cdv, cdq, ckcD, cvcD, cdo })
                (void)cpu.free(id);
            for (auto id : { gdk, gdv, gdq, gkcD, gvcD, gdo })
                (void)gpu.free(id);
        }
    }

    // Qwen4Exp Hyper-Connection & Sparse MoE kernel parity (REQ-019, OCL-002).
    {
        constexpr std::size_t hcCount = 4;
        constexpr std::size_t hidden  = 64;
        constexpr std::size_t loDim   = 16;
        std::vector<float> hcX(hcCount * hidden);
        std::vector<float> hcW(hidden);
        std::vector<float> hcGate(hcCount * hidden);
        std::vector<float> hcLo(loDim + hcCount);
        std::vector<float> blockOut(hidden);
        for (std::size_t i = 0; i < hcX.size(); ++i) {
            hcX[i]    = 0.3F * std::sin(static_cast<float>(i) * 0.11F);
            hcGate[i] = 0.4F * std::cos(static_cast<float>(i) * 0.07F);
        }
        for (std::size_t i = 0; i < hidden; ++i) {
            hcW[i]      = 0.8F + 0.1F * std::sin(static_cast<float>(i) * 0.19F);
            blockOut[i] = 0.25F * std::cos(static_cast<float>(i) * 0.13F);
        }
        for (std::size_t i = 0; i < hcLo.size(); ++i)
            hcLo[i] = 0.6F * std::sin(static_cast<float>(i) * 0.23F) - 0.1F;

        auto cX = uploadFloats(cpu, hcX), cW = uploadFloats(cpu, hcW), cGate = uploadFloats(cpu, hcGate);
        auto cXn = *cpu.allocate(hcX.size() * sizeof(float));
        auto cLo = uploadFloats(cpu, hcLo), cMix = *cpu.allocate(hidden * sizeof(float));
        auto cRes = uploadFloats(cpu, hcX), cBlk = uploadFloats(cpu, blockOut);

        auto gX = uploadFloats(gpu, hcX), gW = uploadFloats(gpu, hcW), gGate = uploadFloats(gpu, hcGate);
        auto gXn = *gpu.allocate(hcX.size() * sizeof(float));
        auto gLo = uploadFloats(gpu, hcLo), gMix = *gpu.allocate(hidden * sizeof(float));
        auto gRes = uploadFloats(gpu, hcX), gBlk = uploadFloats(gpu, blockOut);

        expect(cpu.groupedRmsNorm({ cXn, cX, cW, hcCount, hidden, true, 1e-6F }).has_value()
                && gpu.groupedRmsNorm({ gXn, gX, gW, hcCount, hidden, true, 1e-6F }).has_value(),
            "groupedRmsNorm ok");
        checkParity(
            downloadFloats(gpu, gXn, hcX.size()), downloadFloats(cpu, cXn, hcX.size()), "groupedRmsNorm parity");

        expect(cpu.hcActivateLo(cLo, loDim, hcCount).has_value() && gpu.hcActivateLo(gLo, loDim, hcCount).has_value(),
            "hcActivateLo ok");
        checkParity(
            downloadFloats(gpu, gLo, hcLo.size()), downloadFloats(cpu, cLo, hcLo.size()), "hcActivateLo parity");

        expect(cpu.hcCombineStreams({ cMix, cXn, cGate, hcCount, hidden }).has_value()
                && gpu.hcCombineStreams({ gMix, gXn, gGate, hcCount, hidden }).has_value(),
            "hcCombineStreams ok");
        checkParity(downloadFloats(gpu, gMix, hidden), downloadFloats(cpu, cMix, hidden), "hcCombineStreams parity");

        expect(cpu.hcResidualInject({ cRes, cBlk, cLo, loDim, hcCount, hidden }).has_value()
                && gpu.hcResidualInject({ gRes, gBlk, gLo, loDim, hcCount, hidden }).has_value(),
            "hcResidualInject ok");
        checkParity(
            downloadFloats(gpu, gRes, hcX.size()), downloadFloats(cpu, cRes, hcX.size()), "hcResidualInject parity");

        for (auto id : { cX, cW, cGate, cXn, cLo, cMix, cRes, cBlk })
            (void)cpu.free(id);
        for (auto id : { gX, gW, gGate, gXn, gLo, gMix, gRes, gBlk })
            (void)gpu.free(id);

        // Sparse MoE router + weighted combine + matvec across all 6 weight types.
        constexpr std::size_t numExperts = 8;
        constexpr std::size_t topK       = 3;
        constexpr std::size_t moeRows    = 16;
        constexpr std::size_t moeCols    = 256;
        std::vector<float> routerLogits(numExperts);
        for (std::size_t i = 0; i < numExperts; ++i)
            routerLogits[i] = 0.5F * std::sin(static_cast<float>(i) * 1.13F + 0.2F) + 0.05F * static_cast<float>(i);

        auto cLogits = uploadFloats(cpu, routerLogits), gLogits = uploadFloats(gpu, routerLogits);
        auto cIds = *cpu.allocate(topK * sizeof(std::uint32_t)), gIds = *gpu.allocate(topK * sizeof(std::uint32_t));
        auto cWts = *cpu.allocate(topK * sizeof(float)), gWts = *gpu.allocate(topK * sizeof(float));

        expect(cpu.moeTopKRouter({ cIds, cWts, cLogits, numExperts, topK }).has_value()
                && gpu.moeTopKRouter({ gIds, gWts, gLogits, numExperts, topK }).has_value(),
            "moeTopKRouter ok");
        std::vector<std::uint32_t> cpuIds(topK, 0U), gpuIds(topK, 0U);
        expect(cpu.download(cIds, std::as_writable_bytes(std::span(cpuIds))).has_value()
                && gpu.download(gIds, std::as_writable_bytes(std::span(gpuIds))).has_value(),
            "download router ids");
        for (std::size_t k = 0; k < topK; ++k)
            expect(gpuIds[k] == cpuIds[k], "moeTopKRouter id parity");
        checkParity(downloadFloats(gpu, gWts, topK), downloadFloats(cpu, cWts, topK), "moeTopKRouter weight parity");

        std::vector<float> moeX(moeCols);
        std::vector<float> moeXStrided(topK * moeCols);
        for (std::size_t i = 0; i < moeCols; ++i)
            moeX[i] = 0.1F * std::cos(static_cast<float>(i) * 0.09F);
        for (std::size_t i = 0; i < moeXStrided.size(); ++i)
            moeXStrided[i] = 0.1F * std::sin(static_cast<float>(i) * 0.05F);
        auto cMx = uploadFloats(cpu, moeX), gMx = uploadFloats(gpu, moeX);
        auto cMxs = uploadFloats(cpu, moeXStrided), gMxs = uploadFloats(gpu, moeXStrided);
        auto cMout = *cpu.allocate(topK * moeRows * sizeof(float)),
             gMout = *gpu.allocate(topK * moeRows * sizeof(float));

        auto testMoeType = [&](gguf::TensorType type, std::span<const std::byte> bytes, bool strided,
                               std::string_view label) {
            auto cw = *cpu.allocate(bytes.size()), gw = *gpu.allocate(bytes.size());
            expect(cpu.upload(cw, bytes).has_value() && gpu.upload(gw, bytes).has_value(), label);
            expect(cpu.moeMatVec({ cMout, cw, type, strided ? cMxs : cMx, cIds, moeRows, moeCols, topK, strided })
                        .has_value()
                    && gpu.moeMatVec({ gMout, gw, type, strided ? gMxs : gMx, gIds, moeRows, moeCols, topK, strided })
                        .has_value(),
                label);
            const auto got = downloadFloats(gpu, gMout, topK * moeRows);
            const auto ref = downloadFloats(cpu, cMout, topK * moeRows);
            for (std::size_t i = 0; i < got.size(); ++i) {
                const float tol = std::max(1e-3F, 1e-4F * std::abs(ref[i]));
                if (std::abs(got[i] - ref[i]) > tol) {
                    std::cerr << label << " idx=" << i << " got=" << got[i] << " ref=" << ref[i]
                              << " diff=" << std::abs(got[i] - ref[i]) << " tol=" << tol << '\n';
                    expect(false, label);
                }
            }
            (void)cpu.free(cw);
            (void)gpu.free(gw);
        };

        std::vector<float> mf32(numExperts * moeRows * moeCols);
        for (std::size_t i = 0; i < mf32.size(); ++i)
            mf32[i] = 0.05F * std::sin(static_cast<float>(i) * 0.031F);
        testMoeType(gguf::TensorType::F32, std::as_bytes(std::span(mf32)), false, "moeMatVec F32 parity");

        constexpr std::size_t qkBlocks = numExperts * moeRows * (moeCols / 256);
        constexpr std::size_t q8Blocks = numExperts * moeRows * (moeCols / 32);
        std::vector<gguf::BlockQ4K> mq4(qkBlocks);
        std::vector<gguf::BlockQ5K> mq5(qkBlocks);
        std::vector<gguf::BlockQ6K> mq6(qkBlocks);
        std::vector<gguf::BlockIQ4XS> miq4(qkBlocks);
        std::vector<gguf::BlockQ80> mq8(q8Blocks);
        for (std::size_t b = 0; b < qkBlocks; ++b) {
            mq4[b].d        = 0x3800U;
            mq4[b].dmin     = 0x3400U;
            mq5[b].d        = 0x3800U;
            mq5[b].dmin     = 0x3400U;
            mq6[b].d        = 0x3000U;
            miq4[b].d       = 0x3000U;
            miq4[b].scalesH = static_cast<std::uint16_t>(b & 0xFFFFU);
            for (std::size_t s = 0; s < 4; ++s)
                miq4[b].scalesL[s] = static_cast<std::uint8_t>(((b + s * 3U) & 0xFFU));
            for (std::size_t s = 0; s < 12; ++s) {
                mq4[b].scales[s] = static_cast<std::uint8_t>(((b + s) & 7U) + 1U);
                mq5[b].scales[s] = static_cast<std::uint8_t>(((b + s) & 7U) + 1U);
            }
            for (std::size_t s = 0; s < 16; ++s)
                mq6[b].scales[s] = static_cast<std::int8_t>(static_cast<int>((b + s) % 9U) - 4);
            for (std::size_t q = 0; q < 32; ++q)
                mq5[b].qh[q] = static_cast<std::uint8_t>((b * 7U + q * 11U) & 0xFFU);
            for (std::size_t q = 0; q < 64; ++q)
                mq6[b].qh[q] = static_cast<std::uint8_t>((b * 11U + q * 9U) & 0xFFU);
            for (std::size_t q = 0; q < 128; ++q) {
                mq4[b].qs[q]  = static_cast<std::uint8_t>((b * 3U + q * 5U) & 0xFFU);
                mq5[b].qs[q]  = static_cast<std::uint8_t>((b * 13U + q * 3U) & 0xFFU);
                mq6[b].ql[q]  = static_cast<std::uint8_t>((b * 5U + q * 7U) & 0xFFU);
                miq4[b].qs[q] = static_cast<std::uint8_t>((b * 9U + q * 11U) & 0xFFU);
            }
        }
        for (std::size_t b = 0; b < q8Blocks; ++b) {
            mq8[b].d = 0x3000U;
            for (std::size_t q = 0; q < 32; ++q)
                mq8[b].qs[q] = static_cast<std::int8_t>(static_cast<int>((b * 5U + q * 3U) % 17U) - 8);
        }
        testMoeType(gguf::TensorType::Q4_K, std::as_bytes(std::span(mq4)), false, "moeMatVec Q4_K parity");
        testMoeType(gguf::TensorType::Q5_K, std::as_bytes(std::span(mq5)), false, "moeMatVec Q5_K parity");
        testMoeType(gguf::TensorType::Q6_K, std::as_bytes(std::span(mq6)), true, "moeMatVec Q6_K strided parity");
        testMoeType(gguf::TensorType::Q8_0, std::as_bytes(std::span(mq8)), false, "moeMatVec Q8_0 parity");
        testMoeType(gguf::TensorType::IQ4_XS, std::as_bytes(std::span(miq4)), true, "moeMatVec IQ4_XS strided parity");

        std::vector<float> sharedOut(moeRows);
        for (std::size_t i = 0; i < moeRows; ++i)
            sharedOut[i] = 0.2F * std::cos(static_cast<float>(i) * 0.37F);
        std::vector<float> sharedGate { 0.35F };
        auto cShared = uploadFloats(cpu, sharedOut), gShared = uploadFloats(gpu, sharedOut);
        auto cSGate = uploadFloats(cpu, sharedGate), gSGate = uploadFloats(gpu, sharedGate);
        auto cComb = *cpu.allocate(moeRows * sizeof(float)), gComb = *gpu.allocate(moeRows * sizeof(float));

        expect(cpu.moeWeightedCombine({ cComb, cMout, cWts, cShared, cSGate, moeRows, topK }).has_value()
                && gpu.moeWeightedCombine({ gComb, gMout, gWts, gShared, gSGate, moeRows, topK }).has_value(),
            "moeWeightedCombine ok");
        checkParity(
            downloadFloats(gpu, gComb, moeRows), downloadFloats(cpu, cComb, moeRows), "moeWeightedCombine parity");

        auto testMoeFused = [&](gguf::TensorType type, std::span<const std::byte> bytes, std::string_view label,
                                std::size_t blocks = 1) {
            // OCL-005-04 exercises one block, the Qwen4 decode width and an incomplete final group.
            std::vector<std::byte> packed;
            std::vector<float> input;
            for (std::size_t b = 0; b < blocks; ++b) {
                packed.insert(packed.end(), bytes.begin(), bytes.end());
                for (float x : moeX)
                    input.push_back(x / static_cast<float>(b + 1U));
            }
            bytes         = std::span<const std::byte>(packed);
            const auto cx = uploadFloats(cpu, input);
            const auto gx = uploadFloats(gpu, input);
            auto cg = *cpu.allocate(bytes.size()), cu = *cpu.allocate(bytes.size());
            auto gg = *gpu.allocate(bytes.size()), gu = *gpu.allocate(bytes.size());
            expect(cpu.upload(cg, bytes).has_value() && cpu.upload(cu, bytes).has_value()
                    && gpu.upload(gg, bytes).has_value() && gpu.upload(gu, bytes).has_value(),
                label);
            expect(cpu.moeFusedSwiGlu({ cMout, cg, cu, type, cx, cIds, moeRows, input.size(), topK }).has_value()
                    && gpu.moeFusedSwiGlu({ gMout, gg, gu, type, gx, gIds, moeRows, input.size(), topK }).has_value(),
                label);
            const auto got = downloadFloats(gpu, gMout, topK * moeRows);
            const auto ref = downloadFloats(cpu, cMout, topK * moeRows);
            for (std::size_t i = 0; i < got.size(); ++i) {
                const float tol = std::max(1e-3F, 1e-4F * std::abs(ref[i]));
                if (!std::isfinite(got[i]) || (std::abs(got[i] - ref[i]) > tol)) {
                    std::cerr << label << " idx=" << i << " got=" << got[i] << " ref=" << ref[i]
                              << " diff=" << std::abs(got[i] - ref[i]) << " tol=" << tol << '\n';
                    expect(false, label);
                }
            }
            (void)cpu.free(cx);
            (void)gpu.free(gx);
            (void)cpu.free(cg);
            (void)cpu.free(cu);
            (void)gpu.free(gg);
            (void)gpu.free(gu);
        };
        testMoeFused(gguf::TensorType::Q4_K, std::as_bytes(std::span(mq4)), "moeFusedSwiGlu Q4_K parity");
        testMoeFused(gguf::TensorType::Q5_K, std::as_bytes(std::span(mq5)), "moeFusedSwiGlu Q5_K parity");
        testMoeFused(gguf::TensorType::IQ4_XS, std::as_bytes(std::span(miq4)), "moeFusedSwiGlu IQ4_XS parity");

        for (const std::size_t blocks : { 8U, 9U }) {
            testMoeFused(gguf::TensorType::Q4_K, std::as_bytes(std::span(mq4)), "Q4_K expert block order", blocks);
            testMoeFused(gguf::TensorType::Q5_K, std::as_bytes(std::span(mq5)), "Q5_K expert block order", blocks);
        }

        // Grouped MoE CSR schedule + RDNA 4 WMMA multi-tile parity (batch=48, topK=4, numExperts=8).
        // Distribution: expert 0=0, 1=5 (<=16), 2=19 (17..32), 3=40 (>32 multi-tile), 4..7=remainder.
        {
            constexpr std::size_t gBatch  = 48;
            constexpr std::size_t gTopK   = 4;
            constexpr std::size_t gActive = gBatch * gTopK;
            constexpr std::size_t gExp    = 8;
            constexpr std::size_t gRows   = 128;
            constexpr std::size_t gCols   = 256;

            std::vector<std::uint32_t> gIdsVec(gActive, 4U);
            std::size_t cursor = 0;
            auto assign        = [&](std::uint32_t e, std::size_t count) {
                for (std::size_t n = 0; n < count && cursor < gActive; ++n)
                    gIdsVec[cursor++] = e;
            };
            assign(1U, 5);
            assign(2U, 19);
            assign(3U, 40);
            assign(4U, 32);
            assign(5U, 16);
            assign(6U, 33);
            while (cursor < gActive)
                gIdsVec[cursor++] = 7U;
            // Interleave deterministically so slot scatter is non-contiguous.
            for (std::size_t i = 0; i + 7 < gActive; i += 3)
                std::swap(gIdsVec[i], gIdsVec[(i * 11 + 5) % gActive]);

            std::vector<float> gxVec(gBatch * gCols);
            for (std::size_t i = 0; i < gxVec.size(); ++i)
                gxVec[i] = 0.04F * std::sin(static_cast<float>(i) * 0.071F);
            std::vector<float> gxStridedVec(gActive * gCols);
            for (std::size_t i = 0; i < gxStridedVec.size(); ++i)
                gxStridedVec[i] = 0.04F * std::cos(static_cast<float>(i) * 0.053F);

            auto cGI   = *cpu.allocate(gActive * sizeof(std::uint32_t));
            auto cGO   = *cpu.allocate((gExp + 1) * sizeof(std::uint32_t));
            auto cGS   = *cpu.allocate(gActive * sizeof(std::uint32_t));
            auto cGX   = uploadFloats(cpu, gxVec);
            auto cGXs  = uploadFloats(cpu, gxStridedVec);
            auto cGOut = *cpu.allocate(gActive * gRows * sizeof(float));

            auto gGI   = *gpu.allocate(gActive * sizeof(std::uint32_t));
            auto gGO   = *gpu.allocate((gExp + 1) * sizeof(std::uint32_t));
            auto gGS   = *gpu.allocate(gActive * sizeof(std::uint32_t));
            auto gGX   = uploadFloats(gpu, gxVec);
            auto gGXs  = uploadFloats(gpu, gxStridedVec);
            auto gGOut = *gpu.allocate(gActive * gRows * sizeof(float));

            expect(cpu.upload(cGI, std::as_bytes(std::span(gIdsVec))).has_value()
                    && gpu.upload(gGI, std::as_bytes(std::span(gIdsVec))).has_value(),
                "upload grouped expert ids");
            expect(cpu.moeBuildExpertSchedule(cGO, cGS, cGI, gActive, gExp).has_value()
                    && gpu.moeBuildExpertSchedule(gGO, gGS, gGI, gActive, gExp).has_value(),
                "moeBuildExpertSchedule ok");
            std::vector<std::uint32_t> cOffs(gExp + 1, 0U), gOffs(gExp + 1, 0U);
            expect(cpu.download(cGO, std::as_writable_bytes(std::span(cOffs))).has_value()
                    && gpu.download(gGO, std::as_writable_bytes(std::span(gOffs))).has_value(),
                "download grouped offsets");
            for (std::size_t e = 0; e <= gExp; ++e)
                expect(gOffs[e] == cOffs[e], "moeBuildExpertSchedule offset parity");

            constexpr std::size_t gQkBlocks = gExp * gRows * (gCols / 256);
            std::vector<gguf::BlockQ4K> gq4(gQkBlocks);
            std::vector<gguf::BlockQ5K> gq5(gQkBlocks);
            std::vector<gguf::BlockQ6K> gq6(gQkBlocks);
            std::vector<gguf::BlockIQ4XS> giq4(gQkBlocks);
            for (std::size_t b = 0; b < gQkBlocks; ++b) {
                gq4[b].d        = 0x3800U;
                gq4[b].dmin     = 0x3400U;
                gq5[b].d        = 0x3800U;
                gq5[b].dmin     = 0x3400U;
                gq6[b].d        = 0x3000U;
                giq4[b].d       = 0x3000U;
                giq4[b].scalesH = static_cast<std::uint16_t>(b & 0xFFFFU);
                for (std::size_t s = 0; s < 4; ++s)
                    giq4[b].scalesL[s] = static_cast<std::uint8_t>((b + s * 3U) & 0xFFU);
                for (std::size_t s = 0; s < 12; ++s) {
                    gq4[b].scales[s] = static_cast<std::uint8_t>(((b + s) & 7U) + 1U);
                    gq5[b].scales[s] = static_cast<std::uint8_t>(((b + s) & 7U) + 1U);
                }
                for (std::size_t s = 0; s < 16; ++s)
                    gq6[b].scales[s] = static_cast<std::int8_t>(static_cast<int>((b + s) % 9U) - 4);
                for (std::size_t q = 0; q < 32; ++q)
                    gq5[b].qh[q] = static_cast<std::uint8_t>((b * 7U + q * 11U) & 0xFFU);
                for (std::size_t q = 0; q < 64; ++q)
                    gq6[b].qh[q] = static_cast<std::uint8_t>((b * 11U + q * 9U) & 0xFFU);
                for (std::size_t q = 0; q < 128; ++q) {
                    gq4[b].qs[q]  = static_cast<std::uint8_t>((b * 3U + q * 5U) & 0xFFU);
                    gq5[b].qs[q]  = static_cast<std::uint8_t>((b * 13U + q * 3U) & 0xFFU);
                    gq6[b].ql[q]  = static_cast<std::uint8_t>((b * 5U + q * 7U) & 0xFFU);
                    giq4[b].qs[q] = static_cast<std::uint8_t>((b * 9U + q * 11U) & 0xFFU);
                }
            }

            auto checkWmmaParity
                = [&](const std::vector<float>& got, const std::vector<float>& ref, std::string_view label) {
                      float maxRef = 1.0F;
                      for (float v : ref)
                          maxRef = std::max(maxRef, std::abs(v));
                      const float tol = std::max(2e-2F, 5e-3F * maxRef);
                      for (std::size_t i = 0; i < got.size(); ++i) {
                          if (std::abs(got[i] - ref[i]) > tol) {
                              std::cerr << label << " idx=" << i << " got=" << got[i] << " ref=" << ref[i]
                                        << " diff=" << std::abs(got[i] - ref[i]) << " tol=" << tol << '\n';
                              expect(false, label);
                          }
                      }
                  };

            auto testGroupedSwiGlu
                = [&](gguf::TensorType type, std::span<const std::byte> bytes, std::string_view label) {
                      auto cw = *cpu.allocate(bytes.size()), gw = *gpu.allocate(bytes.size());
                      expect(cpu.upload(cw, bytes).has_value() && gpu.upload(gw, bytes).has_value(), label);
                      expect(cpu.moeGroupedFusedSwiGlu(
                                    { cGOut, cw, cw, type, cGX, cGI, cGO, cGS, gRows, gCols, gExp, gActive, gTopK })
                                  .has_value()
                              && gpu
                                  .moeGroupedFusedSwiGlu(
                                      { gGOut, gw, gw, type, gGX, gGI, gGO, gGS, gRows, gCols, gExp, gActive, gTopK })
                                  .has_value(),
                          label);
                      checkWmmaParity(downloadFloats(gpu, gGOut, gActive * gRows),
                          downloadFloats(cpu, cGOut, gActive * gRows), label);
                      (void)cpu.free(cw);
                      (void)gpu.free(gw);
                  };
            auto testGroupedMatMul = [&](gguf::TensorType type, std::span<const std::byte> bytes, bool strided,
                                         std::string_view label) {
                auto cw = *cpu.allocate(bytes.size()), gw = *gpu.allocate(bytes.size());
                expect(cpu.upload(cw, bytes).has_value() && gpu.upload(gw, bytes).has_value(), label);
                const std::size_t gs = strided ? 1 : gTopK;
                expect(cpu.moeGroupedMatMul(
                              { cGOut, cw, type, strided ? cGXs : cGX, cGI, cGO, cGS, gRows, gCols, gExp, gActive, gs })
                            .has_value()
                        && gpu
                            .moeGroupedMatMul({ gGOut, gw, type, strided ? gGXs : gGX, gGI, gGO, gGS, gRows, gCols,
                                gExp, gActive, gs })
                            .has_value(),
                    label);
                checkWmmaParity(
                    downloadFloats(gpu, gGOut, gActive * gRows), downloadFloats(cpu, cGOut, gActive * gRows), label);
                (void)cpu.free(cw);
                (void)gpu.free(gw);
            };

            testGroupedSwiGlu(
                gguf::TensorType::Q4_K, std::as_bytes(std::span(gq4)), "moeGroupedFusedSwiGlu Q4_K parity");
            testGroupedSwiGlu(
                gguf::TensorType::Q5_K, std::as_bytes(std::span(gq5)), "moeGroupedFusedSwiGlu Q5_K parity");
            testGroupedSwiGlu(
                gguf::TensorType::IQ4_XS, std::as_bytes(std::span(giq4)), "moeGroupedFusedSwiGlu IQ4_XS parity");
            testGroupedMatMul(
                gguf::TensorType::Q4_K, std::as_bytes(std::span(gq4)), false, "moeGroupedMatMul Q4_K parity");
            testGroupedMatMul(
                gguf::TensorType::Q5_K, std::as_bytes(std::span(gq5)), false, "moeGroupedMatMul Q5_K parity");
            testGroupedMatMul(
                gguf::TensorType::Q6_K, std::as_bytes(std::span(gq6)), true, "moeGroupedMatMul Q6_K strided parity");
            testGroupedMatMul(gguf::TensorType::IQ4_XS, std::as_bytes(std::span(giq4)), true,
                "moeGroupedMatMul IQ4_XS strided parity");

            for (auto id : { cGI, cGO, cGS, cGX, cGXs, cGOut })
                (void)cpu.free(id);
            for (auto id : { gGI, gGO, gGS, gGX, gGXs, gGOut })
                (void)gpu.free(id);
        }

        // Production-dimension router parity (256 experts, top-8, batch=4).
        {
            constexpr std::size_t prodExp   = 256;
            constexpr std::size_t prodTopK  = 8;
            constexpr std::size_t prodBatch = 4;
            std::vector<float> pLogits(prodBatch * prodExp);
            for (std::size_t i = 0; i < pLogits.size(); ++i)
                pLogits[i] = 1.5F * std::sin(static_cast<float>(i) * 0.73F) + 0.002F * static_cast<float>(i % prodExp);
            auto cPL = uploadFloats(cpu, pLogits), gPL = uploadFloats(gpu, pLogits);
            auto cPI = *cpu.allocate(prodBatch * prodTopK * sizeof(std::uint32_t)),
                 gPI = *gpu.allocate(prodBatch * prodTopK * sizeof(std::uint32_t));
            auto cPW = *cpu.allocate(prodBatch * prodTopK * sizeof(float)),
                 gPW = *gpu.allocate(prodBatch * prodTopK * sizeof(float));
            expect(cpu.moeTopKRouter({ cPI, cPW, cPL, prodExp, prodTopK, prodBatch }).has_value()
                    && gpu.moeTopKRouter({ gPI, gPW, gPL, prodExp, prodTopK, prodBatch }).has_value(),
                "prod moeTopKRouter 256/8 batch=4 ok");
            std::vector<std::uint32_t> cpIds(prodBatch * prodTopK, 0U), gpIds(prodBatch * prodTopK, 0U);
            expect(cpu.download(cPI, std::as_writable_bytes(std::span(cpIds))).has_value()
                    && gpu.download(gPI, std::as_writable_bytes(std::span(gpIds))).has_value(),
                "download prod router ids");
            for (std::size_t k = 0; k < cpIds.size(); ++k)
                expect(gpIds[k] == cpIds[k], "prod moeTopKRouter 256/8 batch=4 id parity");
            checkParity(downloadFloats(gpu, gPW, prodBatch * prodTopK), downloadFloats(cpu, cPW, prodBatch * prodTopK),
                "prod moeTopKRouter 256/8 batch=4 weight parity");
            for (auto id : { cPL, cPI, cPW })
                (void)cpu.free(id);
            for (auto id : { gPL, gPI, gPW })
                (void)gpu.free(id);
        }

        // Batched copyFloatSliceBatch & batched HC parity (batch=4).
        {
            constexpr std::size_t bN      = 4;
            constexpr std::size_t bStride = 16;
            constexpr std::size_t bOff    = 5;
            constexpr std::size_t bLen    = 7;
            std::vector<float> sData(bN * bStride);
            for (std::size_t i = 0; i < sData.size(); ++i)
                sData[i] = static_cast<float>(i) * 0.25F - 3.0F;
            auto cSrc = uploadFloats(cpu, sData), gSrc = uploadFloats(gpu, sData);
            auto cSl = *cpu.allocate(bN * bLen * sizeof(float)), gSl = *gpu.allocate(bN * bLen * sizeof(float));
            expect(cpu.copyFloatSliceBatch({ cSl, cSrc, bStride, bOff, bLen, bN }).has_value()
                    && gpu.copyFloatSliceBatch({ gSl, gSrc, bStride, bOff, bLen, bN }).has_value(),
                "copyFloatSliceBatch ok");
            checkParity(
                downloadFloats(gpu, gSl, bN * bLen), downloadFloats(cpu, cSl, bN * bLen), "copyFloatSliceBatch parity");
            (void)cpu.free(cSrc);
            (void)cpu.free(cSl);
            (void)gpu.free(gSrc);
            (void)gpu.free(gSl);

            std::vector<float> bHcX(bN * hcCount * hidden), bHcW(hcCount * hidden), bHcGate(bN * hcCount * hidden);
            std::vector<float> bHcLo(bN * (loDim + hcCount)), bBlkOut(bN * hidden);
            for (std::size_t i = 0; i < bHcX.size(); ++i) {
                bHcX[i]    = 0.25F * std::sin(static_cast<float>(i) * 0.17F);
                bHcGate[i] = 0.3F * std::cos(static_cast<float>(i) * 0.09F);
            }
            for (std::size_t i = 0; i < bHcW.size(); ++i)
                bHcW[i] = 0.7F + 0.15F * std::sin(static_cast<float>(i) * 0.21F);
            for (std::size_t i = 0; i < bHcLo.size(); ++i)
                bHcLo[i] = 0.5F * std::sin(static_cast<float>(i) * 0.29F) - 0.1F;
            for (std::size_t i = 0; i < bBlkOut.size(); ++i)
                bBlkOut[i] = 0.2F * std::cos(static_cast<float>(i) * 0.13F);
            auto cBX = uploadFloats(cpu, bHcX), cBW = uploadFloats(cpu, bHcW), cBG = uploadFloats(cpu, bHcGate);
            auto cBXn = *cpu.allocate(bHcX.size() * sizeof(float)), cBL = uploadFloats(cpu, bHcLo);
            auto cBM = *cpu.allocate(bN * hidden * sizeof(float)), cBR = uploadFloats(cpu, bHcX),
                 cBB = uploadFloats(cpu, bBlkOut);
            auto gBX = uploadFloats(gpu, bHcX), gBW = uploadFloats(gpu, bHcW), gBG = uploadFloats(gpu, bHcGate);
            auto gBXn = *gpu.allocate(bHcX.size() * sizeof(float)), gBL = uploadFloats(gpu, bHcLo);
            auto gBM = *gpu.allocate(bN * hidden * sizeof(float)), gBR = uploadFloats(gpu, bHcX),
                 gBB = uploadFloats(gpu, bBlkOut);
            expect(cpu.groupedRmsNorm({ cBXn, cBX, cBW, bN * hcCount, hidden, false, 1e-6F, hcCount }).has_value()
                    && gpu.groupedRmsNorm({ gBXn, gBX, gBW, bN * hcCount, hidden, false, 1e-6F, hcCount }).has_value(),
                "batched groupedRmsNorm ok");
            checkParity(downloadFloats(gpu, gBXn, bHcX.size()), downloadFloats(cpu, cBXn, bHcX.size()),
                "batched groupedRmsNorm parity");
            expect(cpu.hcActivateLo(cBL, loDim, hcCount, bN).has_value()
                    && gpu.hcActivateLo(gBL, loDim, hcCount, bN).has_value(),
                "batched hcActivateLo ok");
            checkParity(downloadFloats(gpu, gBL, bHcLo.size()), downloadFloats(cpu, cBL, bHcLo.size()),
                "batched hcActivateLo parity");
            {
                auto cBL2 = uploadFloats(cpu, bHcLo), cBLo = *cpu.allocate(bN * loDim * sizeof(float));
                auto gBL2 = uploadFloats(gpu, bHcLo), gBLo = *gpu.allocate(bN * loDim * sizeof(float));
                expect(cpu.hcActivateLo(cBL2, loDim, hcCount, bN, cBLo).has_value()
                        && gpu.hcActivateLo(gBL2, loDim, hcCount, bN, gBLo).has_value(),
                    "batched hcActivateLo loOnlyDst ok");
                checkParity(downloadFloats(gpu, gBLo, bN * loDim), downloadFloats(cpu, cBLo, bN * loDim),
                    "batched hcActivateLo loOnlyDst parity");
                (void)cpu.free(cBL2);
                (void)cpu.free(cBLo);
                (void)gpu.free(gBL2);
                (void)gpu.free(gBLo);
            }
            expect(cpu.hcCombineStreams({ cBM, cBXn, cBG, hcCount, hidden, bN }).has_value()
                    && gpu.hcCombineStreams({ gBM, gBXn, gBG, hcCount, hidden, bN }).has_value(),
                "batched hcCombineStreams ok");
            checkParity(downloadFloats(gpu, gBM, bN * hidden), downloadFloats(cpu, cBM, bN * hidden),
                "batched hcCombineStreams parity");
            expect(cpu.hcResidualInject({ cBR, cBB, cBL, loDim, hcCount, hidden, bN }).has_value()
                    && gpu.hcResidualInject({ gBR, gBB, gBL, loDim, hcCount, hidden, bN }).has_value(),
                "batched hcResidualInject ok");
            checkParity(downloadFloats(gpu, gBR, bHcX.size()), downloadFloats(cpu, cBR, bHcX.size()),
                "batched hcResidualInject parity");
            for (const bool broadcast : { false, true }) {
                std::vector<float> bWUse = broadcast
                    ? std::vector<float>(bHcW.begin(), bHcW.begin() + static_cast<std::ptrdiff_t>(hidden))
                    : bHcW;
                auto cBRf = uploadFloats(cpu, bHcX), cBNf = *cpu.allocate(bHcX.size() * sizeof(float)),
                     cBWf = uploadFloats(cpu, bWUse);
                auto gBRf = uploadFloats(gpu, bHcX), gBNf = *gpu.allocate(bHcX.size() * sizeof(float)),
                     gBWf = uploadFloats(gpu, bWUse);
                expect(cpu.hcResidualInjectAndNorm(
                              { cBRf, cBNf, cBB, cBL, cBWf, loDim, hcCount, hidden, broadcast, 1e-6F, hcCount, bN })
                            .has_value()
                        && gpu
                            .hcResidualInjectAndNorm(
                                { gBRf, gBNf, gBB, gBL, gBWf, loDim, hcCount, hidden, broadcast, 1e-6F, hcCount, bN })
                            .has_value(),
                    "batched hcResidualInjectAndNorm ok");
                checkParity(downloadFloats(gpu, gBRf, bHcX.size()), downloadFloats(cpu, cBRf, bHcX.size()),
                    broadcast ? "batched hcResidualInjectAndNorm bcast res" : "batched hcResidualInjectAndNorm res");
                checkParity(downloadFloats(gpu, gBNf, bHcX.size()), downloadFloats(cpu, cBNf, bHcX.size()),
                    broadcast ? "batched hcResidualInjectAndNorm bcast norm" : "batched hcResidualInjectAndNorm norm");
                for (auto id : { cBRf, cBNf, cBWf })
                    (void)cpu.free(id);
                for (auto id : { gBRf, gBNf, gBWf })
                    (void)gpu.free(id);
            }
            {
                expect(gpu.flush().has_value(), "gpu flush ok");
                const std::vector<float> fpSrc { 0.0F, 1.0F, -2.5F, 0.125F, 42.0F, -0.0625F, 3.25F, -7.5F };
                auto cS = uploadFloats(cpu, fpSrc), cH = *cpu.allocate(fpSrc.size() * sizeof(std::uint16_t)),
                     cO = *cpu.allocate(fpSrc.size() * sizeof(float));
                auto gS = uploadFloats(gpu, fpSrc), gH = *gpu.allocate(fpSrc.size() * sizeof(std::uint16_t)),
                     gO = *gpu.allocate(fpSrc.size() * sizeof(float));
                expect(cpu.f32ToF16(cH, cS, fpSrc.size()).has_value() && cpu.f16ToF32(cO, cH, fpSrc.size()).has_value()
                        && gpu.f32ToF16(gH, gS, fpSrc.size()).has_value()
                        && gpu.f16ToF32(gO, gH, fpSrc.size()).has_value(),
                    "gpu f32ToF16/f16ToF32 ok");
                checkParity(downloadFloats(gpu, gO, fpSrc.size()), downloadFloats(cpu, cO, fpSrc.size()),
                    "f32/f16 round-trip parity");
                for (auto id : { cS, cH, cO })
                    (void)cpu.free(id);
                for (auto id : { gS, gH, gO })
                    (void)gpu.free(id);
            }
            for (auto id : { cBX, cBW, cBG, cBXn, cBL, cBM, cBR, cBB })
                (void)cpu.free(id);
            for (auto id : { gBX, gBW, gBG, gBXn, gBL, gBM, gBR, gBB })
                (void)gpu.free(id);
        }

        for (auto id : { cLogits, cIds, cWts, cMx, cMxs, cMout, cShared, cSGate, cComb })
            (void)cpu.free(id);
        for (auto id : { gLogits, gIds, gWts, gMx, gMxs, gMout, gShared, gSGate, gComb })
            (void)gpu.free(id);
    }

    // On-device applyTokenPenalties() and 2-stage bitonic topKSelect() parity vs CPU (REQ-009, REQ-019, OCL-002).
    {
        // 1. applyTokenPenalties parity with non-zero tokenOffset.
        constexpr std::size_t shardN    = 1024;
        constexpr std::size_t tokOffset = 500;
        std::vector<float> initLogits(shardN);
        for (std::size_t i = 0; i < shardN; ++i)
            initLogits[i] = std::sin(static_cast<float>(i) * 0.07F) * 6.0F;
        const std::vector<std::uint32_t> seenIds { 12U, 500U, 513U, 777U, 1523U, 1524U, 9999U };

        auto cLogits = uploadFloats(cpu, initLogits);
        auto gLogits = uploadFloats(gpu, initLogits);
        auto cSeen   = *cpu.allocate(seenIds.size() * sizeof(std::uint32_t));
        auto gSeen   = *gpu.allocate(seenIds.size() * sizeof(std::uint32_t));
        expect(cpu.upload(cSeen, std::as_bytes(std::span(seenIds))).has_value()
                && gpu.upload(gSeen, std::as_bytes(std::span(seenIds))).has_value(),
            "seenIds upload");
        expect(cpu.applyTokenPenalties({ cLogits, shardN, cSeen, seenIds.size(), 1.15F, 0.35F, tokOffset }).has_value()
                && gpu.applyTokenPenalties({ gLogits, shardN, gSeen, seenIds.size(), 1.15F, 0.35F, tokOffset })
                    .has_value(),
            "applyTokenPenalties parity exec");
        const auto cPen = downloadFloats(cpu, cLogits, shardN);
        const auto gPen = downloadFloats(gpu, gLogits, shardN);
        for (std::size_t i = 0; i < shardN; ++i)
            expect(approx(gPen[i], cPen[i], 1e-5F), "applyTokenPenalties GPU-vs-CPU parity");

        // 2. Single-group topKSelect (count=32, tie-break + NaN).
        std::vector<float> smallX(32);
        for (std::size_t i = 0; i < 32; ++i)
            smallX[i] = static_cast<float>(i % 7) - 3.0F;
        smallX[11]  = std::numeric_limits<float>::quiet_NaN();
        auto cSmall = uploadFloats(cpu, smallX);
        auto gSmall = uploadFloats(gpu, smallX);
        auto cTv    = *cpu.allocate(256 * sizeof(float));
        auto cTi    = *cpu.allocate(256 * sizeof(std::uint32_t));
        auto gTv    = *gpu.allocate(256 * sizeof(float));
        auto gTi    = *gpu.allocate(256 * sizeof(std::uint32_t));
        expect(cpu.topKSelect(cTv, cTi, cSmall, 32, 32).has_value()
                && gpu.topKSelect(gTv, gTi, gSmall, 32, 32).has_value(),
            "topKSelect single-group exec");
        const auto cSmallV = downloadFloats(cpu, cTv, 32);
        const auto gSmallV = downloadFloats(gpu, gTv, 32);
        std::vector<std::uint32_t> cSmallI(32), gSmallI(32);
        expect(cpu.download(cTi, std::as_writable_bytes(std::span(cSmallI))).has_value()
                && gpu.download(gTi, std::as_writable_bytes(std::span(gSmallI))).has_value(),
            "topKSelect single-group id download");
        for (std::size_t i = 0; i < 32; ++i) {
            expect(gSmallI[i] == cSmallI[i], "topKSelect single-group exact id parity");
            if (std::isnan(cSmallV[i]))
                expect(std::isnan(gSmallV[i]), "topKSelect single-group NaN parity");
            else
                expect(approx(gSmallV[i], cSmallV[i], 0.0F), "topKSelect single-group exact val parity");
        }

        // 3. Multi-group 2-stage topKSelect (count=4096, k in {20, 64, 256}).
        constexpr std::size_t bigN = 4096;
        std::vector<float> bigX(bigN);
        for (std::size_t i = 0; i < bigN; ++i)
            bigX[i] = std::sin(static_cast<float>(i) * 0.13F) * 4.0F + std::cos(static_cast<float>(i) * 0.031F) * 3.0F;
        bigX[123]  = 9.5F;
        bigX[2345] = 9.5F;
        bigX[4095] = std::numeric_limits<float>::quiet_NaN();
        auto cBig  = uploadFloats(cpu, bigX);
        auto gBig  = uploadFloats(gpu, bigX);
        for (const std::size_t k : { std::size_t { 20 }, std::size_t { 64 }, std::size_t { 256 } }) {
            expect(cpu.topKSelect(cTv, cTi, cBig, bigN, k).has_value()
                    && gpu.topKSelect(gTv, gTi, gBig, bigN, k).has_value(),
                "topKSelect 2-stage exec");
            const auto cv = downloadFloats(cpu, cTv, k);
            const auto gv = downloadFloats(gpu, gTv, k);
            std::vector<std::uint32_t> ci(k), gi(k);
            expect(cpu.download(cTi, std::as_writable_bytes(std::span(ci))).has_value()
                    && gpu.download(gTi, std::as_writable_bytes(std::span(gi))).has_value(),
                "topKSelect 2-stage id download");
            for (std::size_t i = 0; i < k; ++i) {
                expect(gi[i] == ci[i] && approx(gv[i], cv[i], 0.0F), "topKSelect 2-stage exact parity");
            }
        }

        for (auto id : { cLogits, cSeen, cSmall, cBig, cTv, cTi })
            (void)cpu.free(id);
        for (auto id : { gLogits, gSeen, gSmall, gBig, gTv, gTi })
            (void)gpu.free(id);
    }

    // Stage 1: fused headRmsNormRope, kNormRopeKvStore (all 4 KV types), small-K Q5_K MoE, and CSR dedup MoE (REQ-008,
    // REQ-019).
    {
        constexpr std::size_t fBatch = 3;
        constexpr std::size_t fQH    = 4;
        constexpr std::size_t fKVH   = 2;
        constexpr std::size_t fHD    = 256;
        constexpr std::size_t fRope  = 64;
        constexpr std::size_t fPos   = 11;
        constexpr float fFreq        = 10000000.0F;
        constexpr float fEps         = 1e-6F;
        std::vector<float> qIn(fBatch * fQH * fHD), kIn(fBatch * fKVH * fHD), vIn(fBatch * fKVH * fHD), nw(fHD);
        for (std::size_t i = 0; i < qIn.size(); ++i)
            qIn[i] = 0.25F * std::sin(static_cast<float>(i) * 0.037F + 0.1F);
        for (std::size_t i = 0; i < kIn.size(); ++i) {
            kIn[i] = 0.25F * std::cos(static_cast<float>(i) * 0.043F - 0.2F);
            vIn[i] = 0.30F * std::sin(static_cast<float>(i) * 0.029F + 0.5F);
        }
        for (std::size_t i = 0; i < fHD; ++i)
            nw[i] = 0.8F + 0.3F * std::sin(static_cast<float>(i) * 0.11F);

        auto cQ = uploadFloats(cpu, qIn), cK = uploadFloats(cpu, kIn), cV = uploadFloats(cpu, vIn),
             cNW   = uploadFloats(cpu, nw);
        auto cQOut = *cpu.allocate(qIn.size() * sizeof(float));
        auto gQ = uploadFloats(gpu, qIn), gK = uploadFloats(gpu, kIn), gV = uploadFloats(gpu, vIn),
             gNW   = uploadFloats(gpu, nw);
        auto gQOut = *gpu.allocate(qIn.size() * sizeof(float));

        expect(cpu.headRmsNormRope({ cQOut, cQ, cNW, fQH, fHD, fPos, fFreq, fRope, fBatch, fEps }).has_value()
                && gpu.headRmsNormRope({ gQOut, gQ, gNW, fQH, fHD, fPos, fFreq, fRope, fBatch, fEps }).has_value(),
            "headRmsNormRope ok");
        checkParity(
            downloadFloats(gpu, gQOut, qIn.size()), downloadFloats(cpu, cQOut, qIn.size()), "headRmsNormRope parity");

        for (const auto kvType : { compute::KvCacheType::F32, compute::KvCacheType::F16, compute::KvCacheType::Q8_0,
                 compute::KvCacheType::Q4_0 }) {
            const std::size_t rowBytes   = compute::kvCacheRowBytes(kvType, fKVH * fHD);
            const std::size_t cacheBytes = (fPos + fBatch) * rowBytes;
            std::vector<std::byte> zeros(cacheBytes, std::byte { 0 });
            auto cKC = *cpu.allocate(cacheBytes), cVC = *cpu.allocate(cacheBytes);
            auto gKC = *gpu.allocate(cacheBytes), gVC = *gpu.allocate(cacheBytes);
            expect(cpu.upload(cKC, zeros).has_value() && cpu.upload(cVC, zeros).has_value()
                    && gpu.upload(gKC, zeros).has_value() && gpu.upload(gVC, zeros).has_value(),
                "init kNormRopeKvStore caches");
            expect(cpu.kNormRopeKvStore({ cKC, cVC, cK, cV, cNW, fKVH, fHD, fPos, fFreq, fRope, fBatch, fEps, kvType })
                        .has_value()
                    && gpu
                        .kNormRopeKvStore(
                            { gKC, gVC, gK, gV, gNW, fKVH, fHD, fPos, fFreq, fRope, fBatch, fEps, kvType })
                        .has_value(),
                "kNormRopeKvStore ok");
            // Verify via attention readback across the stored rows (handles rounding parity cleanly).
            auto cAtt = *cpu.allocate(fBatch * fQH * fHD * sizeof(float));
            auto gAtt = *gpu.allocate(fBatch * fQH * fHD * sizeof(float));
            expect(cpu.gqaAttentionBatch({ cAtt, cQOut, cKC, cVC, fQH, fKVH, fHD, fPos, fBatch,
                                             1.0F / std::sqrt(static_cast<float>(fHD)), kvType })
                        .has_value()
                    && gpu
                        .gqaAttentionBatch({ gAtt, gQOut, gKC, gVC, fQH, fKVH, fHD, fPos, fBatch,
                            1.0F / std::sqrt(static_cast<float>(fHD)), kvType })
                        .has_value(),
                "kNormRopeKvStore attention readback ok");
            checkParity(downloadFloats(gpu, gAtt, fBatch * fQH * fHD), downloadFloats(cpu, cAtt, fBatch * fQH * fHD),
                "kNormRopeKvStore attn parity", kvType == compute::KvCacheType::Q4_0 ? 5e-2F : 5e-3F);
            for (auto id : { cKC, cVC, cAtt })
                (void)cpu.free(id);
            for (auto id : { gKC, gVC, gAtt })
                (void)gpu.free(id);
        }
        for (auto id : { cQ, cK, cV, cNW, cQOut })
            (void)cpu.free(id);
        for (auto id : { gQ, gK, gV, gNW, gQOut })
            (void)gpu.free(id);

        // Small-K Q5_K half-warp (cols = 512, even rows) + CSR dedup small-batch MoE covering all 7 kernels
        // across cnt = 0, 1, 2, 3, 4, and 5 (multi-tile p += 4 wraparound) plus non-multiple-of-4 rows (67)
        // and multi-row-per-wave tiling (numExperts = 64, rows = 260, active = 16).
        constexpr std::size_t mRows   = 64;
        constexpr std::size_t mCols   = 512;
        constexpr std::size_t mExp    = 4;
        constexpr std::size_t mBatch  = 3;
        constexpr std::size_t mTopK   = 4;
        constexpr std::size_t mActive = mBatch * mTopK;
        const std::vector<std::uint32_t> mIds { 0, 2, 1, 0, 2, 0, 1, 3, 2, 1, 0, 2 };
        std::vector<float> mX(mBatch * mCols);
        for (std::size_t i = 0; i < mX.size(); ++i)
            mX[i] = 0.15F * std::sin(static_cast<float>(i) * 0.031F + 0.2F);

        std::vector<gguf::BlockQ5K> wQ5(mExp * mRows * (mCols / 256));
        for (std::size_t i = 0; i < wQ5.size(); ++i) {
            wQ5[i].d    = 0x2E00U;
            wQ5[i].dmin = 0x2400U;
            for (std::size_t j = 0; j < 12; ++j)
                wQ5[i].scales[j] = static_cast<std::uint8_t>((i + j) % 15U + 1U);
            for (std::size_t j = 0; j < 32; ++j)
                wQ5[i].qh[j] = static_cast<std::uint8_t>((i * 5U + j) & 0xFFU);
            for (std::size_t j = 0; j < 128; ++j)
                wQ5[i].qs[j] = static_cast<std::uint8_t>((i * 11U + j * 3U) & 0xFFU);
        }
        auto cX = uploadFloats(cpu, mX), gX = uploadFloats(gpu, mX);
        auto cIds  = *cpu.allocate(mActive * sizeof(std::uint32_t)),
             gIds  = *gpu.allocate(mActive * sizeof(std::uint32_t));
        auto cOff  = *cpu.allocate((mExp + 1) * sizeof(std::uint32_t)),
             gOff  = *gpu.allocate((mExp + 1) * sizeof(std::uint32_t));
        auto cSlot = *cpu.allocate(mActive * sizeof(std::uint32_t)),
             gSlot = *gpu.allocate(mActive * sizeof(std::uint32_t));
        auto cW5   = *cpu.allocate(wQ5.size() * sizeof(gguf::BlockQ5K)),
             gW5   = *gpu.allocate(wQ5.size() * sizeof(gguf::BlockQ5K));
        auto cOut  = *cpu.allocate(mActive * mRows * sizeof(float)),
             gOut  = *gpu.allocate(mActive * mRows * sizeof(float));
        expect(cpu.upload(cIds, std::as_bytes(std::span(mIds))).has_value()
                && gpu.upload(gIds, std::as_bytes(std::span(mIds))).has_value()
                && cpu.upload(cW5, std::as_bytes(std::span(wQ5))).has_value()
                && gpu.upload(gW5, std::as_bytes(std::span(wQ5))).has_value(),
            "upload small-K Q5_K MoE buffers");
        expect(cpu.moeMatVec({ cOut, cW5, gguf::TensorType::Q5_K, cX, cIds, mRows, mCols, mActive, false, mTopK })
                    .has_value()
                && gpu.moeMatVec({ gOut, gW5, gguf::TensorType::Q5_K, gX, gIds, mRows, mCols, mActive, false, mTopK })
                    .has_value(),
            "small-K Q5_K moeMatVec ok");
        checkParity(downloadFloats(gpu, gOut, mActive * mRows), downloadFloats(cpu, cOut, mActive * mRows),
            "small-K Q5_K moeMatVec parity", 5e-3F);

        expect(cpu.moeBuildExpertSchedule(cOff, cSlot, cIds, mActive, mExp).has_value()
                && gpu.moeBuildExpertSchedule(gOff, gSlot, gIds, mActive, mExp).has_value(),
            "CSR dedup schedule ok");
        expect(cpu.moeGroupedMatMul(
                      { cOut, cW5, gguf::TensorType::Q5_K, cX, cIds, cOff, cSlot, mRows, mCols, mExp, mActive, mTopK })
                    .has_value()
                && gpu
                    .moeGroupedMatMul({ gOut, gW5, gguf::TensorType::Q5_K, gX, gIds, gOff, gSlot, mRows, mCols, mExp,
                        mActive, mTopK })
                    .has_value(),
            "CSR dedup Q5_K matvec ok");
        checkParity(downloadFloats(gpu, gOut, mActive * mRows), downloadFloats(cpu, cOut, mActive * mRows),
            "CSR dedup Q5_K matvec parity", 5e-3F);
        expect(cpu.moeGroupedFusedSwiGlu({ cOut, cW5, cW5, gguf::TensorType::Q5_K, cX, cIds, cOff, cSlot, mRows, mCols,
                                             mExp, mActive, mTopK })
                    .has_value()
                && gpu
                    .moeGroupedFusedSwiGlu({ gOut, gW5, gW5, gguf::TensorType::Q5_K, gX, gIds, gOff, gSlot, mRows,
                        mCols, mExp, mActive, mTopK })
                    .has_value(),
            "CSR dedup Q5_K fused SwiGLU ok");
        checkParity(downloadFloats(gpu, gOut, mActive * mRows), downloadFloats(cpu, cOut, mActive * mRows),
            "CSR dedup Q5_K fused SwiGLU parity", 6e-2F);

        for (auto id : { cX, cIds, cOff, cSlot, cW5, cOut })
            (void)cpu.free(id);
        for (auto id : { gX, gIds, gOff, gSlot, gW5, gOut })
            (void)gpu.free(id);

        // Full 7-kernel CSR dedup parity: cnt = {0, 1, 2, 3, 4, 5}, odd rows = 67, and 64-expert rowsPerWg = 16 path.
        auto runDedupParityCase = [&](std::size_t dRows, std::size_t dCols, std::size_t dExp,
                                      const std::vector<std::uint32_t>& dIds, std::size_t dTopK, std::string_view tag) {
            const std::size_t dActive = dIds.size();
            const std::size_t dBatch  = (dActive + dTopK - 1) / dTopK;
            const std::size_t dBlocks = dExp * dRows * (dCols / 256);
            std::vector<float> dX(dBatch * dCols);
            for (std::size_t i = 0; i < dX.size(); ++i)
                dX[i] = 0.08F * std::sin(static_cast<float>(i) * 0.037F + 0.1F);
            std::vector<float> dXs(dActive * dCols);
            for (std::size_t i = 0; i < dXs.size(); ++i)
                dXs[i] = 0.08F * std::cos(static_cast<float>(i) * 0.029F - 0.2F);

            std::vector<gguf::BlockQ4K> dq4(dBlocks);
            std::vector<gguf::BlockQ5K> dq5(dBlocks);
            std::vector<gguf::BlockQ6K> dq6(dBlocks);
            std::vector<gguf::BlockIQ4XS> diq4(dBlocks);
            for (std::size_t b = 0; b < dBlocks; ++b) {
                dq4[b].d        = 0x2E00U;
                dq4[b].dmin     = 0x2400U;
                dq5[b].d        = 0x2E00U;
                dq5[b].dmin     = 0x2400U;
                dq6[b].d        = 0x2C00U;
                diq4[b].d       = 0x2C00U;
                diq4[b].scalesH = static_cast<std::uint16_t>((b * 3U) & 0xFFFFU);
                for (std::size_t s = 0; s < 4; ++s)
                    diq4[b].scalesL[s] = static_cast<std::uint8_t>((b + s * 5U) & 0xFFU);
                for (std::size_t s = 0; s < 12; ++s) {
                    dq4[b].scales[s] = static_cast<std::uint8_t>((b + s) % 15U + 1U);
                    dq5[b].scales[s] = static_cast<std::uint8_t>((b + s * 2U) % 15U + 1U);
                }
                for (std::size_t s = 0; s < 16; ++s)
                    dq6[b].scales[s] = static_cast<std::int8_t>(static_cast<int>((b + s) % 9U) - 4);
                for (std::size_t q = 0; q < 32; ++q)
                    dq5[b].qh[q] = static_cast<std::uint8_t>((b * 7U + q * 3U) & 0xFFU);
                for (std::size_t q = 0; q < 64; ++q)
                    dq6[b].qh[q] = static_cast<std::uint8_t>((b * 11U + q * 5U) & 0xFFU);
                for (std::size_t q = 0; q < 128; ++q) {
                    dq4[b].qs[q]  = static_cast<std::uint8_t>((b * 5U + q * 7U) & 0xFFU);
                    dq5[b].qs[q]  = static_cast<std::uint8_t>((b * 9U + q * 3U) & 0xFFU);
                    dq6[b].ql[q]  = static_cast<std::uint8_t>((b * 3U + q * 11U) & 0xFFU);
                    diq4[b].qs[q] = static_cast<std::uint8_t>((b * 13U + q * 5U) & 0xFFU);
                }
            }

            auto cdX = uploadFloats(cpu, dX), gdX = uploadFloats(gpu, dX);
            auto cdXs = uploadFloats(cpu, dXs), gdXs = uploadFloats(gpu, dXs);
            auto cdIds  = *cpu.allocate(dActive * sizeof(std::uint32_t)),
                 gdIds  = *gpu.allocate(dActive * sizeof(std::uint32_t));
            auto cdOff  = *cpu.allocate((dExp + 1) * sizeof(std::uint32_t)),
                 gdOff  = *gpu.allocate((dExp + 1) * sizeof(std::uint32_t));
            auto cdSlot = *cpu.allocate(dActive * sizeof(std::uint32_t)),
                 gdSlot = *gpu.allocate(dActive * sizeof(std::uint32_t));
            auto cdOut  = *cpu.allocate(dActive * dRows * sizeof(float)),
                 gdOut  = *gpu.allocate(dActive * dRows * sizeof(float));
            expect(cpu.upload(cdIds, std::as_bytes(std::span(dIds))).has_value()
                    && gpu.upload(gdIds, std::as_bytes(std::span(dIds))).has_value()
                    && cpu.moeBuildExpertSchedule(cdOff, cdSlot, cdIds, dActive, dExp).has_value()
                    && gpu.moeBuildExpertSchedule(gdOff, gdSlot, gdIds, dActive, dExp).has_value(),
                tag);

            auto checkMatVec
                = [&](gguf::TensorType ty, std::span<const std::byte> bytes, std::size_t gs, std::string_view label) {
                      auto cw = *cpu.allocate(bytes.size()), gw = *gpu.allocate(bytes.size());
                      expect(cpu.upload(cw, bytes).has_value() && gpu.upload(gw, bytes).has_value(), label);
                      expect(cpu.moeGroupedMatMul({ cdOut, cw, ty, (gs == 1) ? cdXs : cdX, cdIds, cdOff, cdSlot, dRows,
                                                      dCols, dExp, dActive, gs })
                                  .has_value()
                              && gpu
                                  .moeGroupedMatMul({ gdOut, gw, ty, (gs == 1) ? gdXs : gdX, gdIds, gdOff, gdSlot,
                                      dRows, dCols, dExp, dActive, gs })
                                  .has_value(),
                          label);
                      checkParity(downloadFloats(gpu, gdOut, dActive * dRows),
                          downloadFloats(cpu, cdOut, dActive * dRows), label, 5e-3F);
                      (void)cpu.free(cw);
                      (void)gpu.free(gw);
                  };
            auto checkSwiGlu = [&](gguf::TensorType ty, std::span<const std::byte> bytes, std::string_view label) {
                auto cw = *cpu.allocate(bytes.size()), gw = *gpu.allocate(bytes.size());
                expect(cpu.upload(cw, bytes).has_value() && gpu.upload(gw, bytes).has_value(), label);
                expect(cpu.moeGroupedFusedSwiGlu(
                              { cdOut, cw, cw, ty, cdX, cdIds, cdOff, cdSlot, dRows, dCols, dExp, dActive, dTopK })
                            .has_value()
                        && gpu
                            .moeGroupedFusedSwiGlu(
                                { gdOut, gw, gw, ty, gdX, gdIds, gdOff, gdSlot, dRows, dCols, dExp, dActive, dTopK })
                            .has_value(),
                    label);
                const auto got = downloadFloats(gpu, gdOut, dActive * dRows);
                const auto ref = downloadFloats(cpu, cdOut, dActive * dRows);
                float maxRef   = 1.0F;
                for (float v : ref)
                    maxRef = std::max(maxRef, std::abs(v));
                checkParity(got, ref, label, std::max(6e-2F, 1e-4F * maxRef));
                (void)cpu.free(cw);
                (void)gpu.free(gw);
            };

            const std::string pfx(tag);
            checkMatVec(gguf::TensorType::Q4_K, std::as_bytes(std::span(dq4)), 1, pfx + " dedup Q4_K matvec");
            checkMatVec(gguf::TensorType::Q5_K, std::as_bytes(std::span(dq5)), dTopK, pfx + " dedup Q5_K matvec");
            checkMatVec(gguf::TensorType::Q6_K, std::as_bytes(std::span(dq6)), 1, pfx + " dedup Q6_K matvec");
            checkMatVec(gguf::TensorType::IQ4_XS, std::as_bytes(std::span(diq4)), 1, pfx + " dedup IQ4_XS matvec");
            checkSwiGlu(gguf::TensorType::Q4_K, std::as_bytes(std::span(dq4)), pfx + " dedup Q4_K swiglu");
            checkSwiGlu(gguf::TensorType::Q5_K, std::as_bytes(std::span(dq5)), pfx + " dedup Q5_K swiglu");
            checkSwiGlu(gguf::TensorType::IQ4_XS, std::as_bytes(std::span(diq4)), pfx + " dedup IQ4_XS swiglu");

            for (auto id : { cdX, cdXs, cdIds, cdOff, cdSlot, cdOut })
                (void)cpu.free(id);
            for (auto id : { gdX, gdXs, gdIds, gdOff, gdSlot, gdOut })
                (void)gpu.free(id);
        };

        // Counts per expert: e0=0, e1=1, e2=2, e3=3, e4=4, e5=5 (15 active slots, odd rows=67).
        runDedupParityCase(67, 256, 6, { 1, 2, 3, 4, 5, 2, 3, 4, 5, 3, 4, 5, 4, 5, 5 }, 3, "odd67");
        // Multi-row-per-wave tiling path (numExperts=64, rows=260, active=16 -> rowsPerWg=16).
        runDedupParityCase(260, 256, 64, { 0, 1, 5, 5, 9, 9, 9, 17, 17, 17, 17, 42, 42, 42, 42, 42 }, 4, "exp64r260");

        // Stage 2: mtpConcatHc parity (batch = 1 and batch = 4, hcCount = 4, hiddenDim = 64) (REQ-008, REQ-019).
        for (const std::size_t mB : { std::size_t { 1 }, std::size_t { 4 } }) {
            constexpr std::size_t mHc = 4;
            constexpr std::size_t mH  = 64;
            std::vector<float> eIn(mB * mH);
            std::vector<float> hIn(mB * mHc * mH);
            for (std::size_t i = 0; i < eIn.size(); ++i)
                eIn[i] = 0.25F * std::cos(static_cast<float>(i) * 0.13F);
            for (std::size_t i = 0; i < hIn.size(); ++i)
                hIn[i] = 0.5F * std::sin(static_cast<float>(i) * 0.07F + 0.3F);
            auto ce = uploadFloats(cpu, eIn), ch = uploadFloats(cpu, hIn);
            auto cd = *cpu.allocate(mB * mHc * 2 * mH * sizeof(float));
            auto ge = uploadFloats(gpu, eIn), gh = uploadFloats(gpu, hIn);
            auto gd = *gpu.allocate(mB * mHc * 2 * mH * sizeof(float));
            expect(cpu.mtpConcatHc({ cd, ce, ch, mHc, mH, mB }).has_value()
                    && gpu.mtpConcatHc({ gd, ge, gh, mHc, mH, mB }).has_value(),
                "mtpConcatHc ok");
            checkParity(downloadFloats(gpu, gd, mB * mHc * 2 * mH), downloadFloats(cpu, cd, mB * mHc * 2 * mH),
                "mtpConcatHc parity", 1e-6F);
            for (auto id : { ce, ch, cd })
                (void)cpu.free(id);
            for (auto id : { ge, gh, gd })
                (void)gpu.free(id);
        }

        // Stage 3: QSA pooling, exact radix top-K selection, and sparse GQA decode/batch parity (all 4 KV types,
        // REQ-008, REQ-019).
        {
            constexpr std::size_t qIdxDim   = 128;
            constexpr std::size_t qIdxHeads = 4;
            constexpr std::size_t qCr       = 4;
            constexpr std::size_t qTopK     = 16; // 4 pools
            constexpr std::size_t qTopPools = qTopK / qCr;
            constexpr std::size_t qMaxSel   = qTopPools * qCr + (qCr - 1);
            constexpr std::size_t qSeq1     = 22; // 5 pools + 2 tail (multi-chunk across boundary!)
            constexpr std::size_t qBatch2   = 10; // total 32 -> 8 pools + 0 tail
            constexpr std::size_t qMaxPools = (qSeq1 + qBatch2) / qCr;
            constexpr std::size_t qQHeads   = 8;
            constexpr std::size_t qKVHeads  = 2;
            constexpr std::size_t qHD       = 256;
            constexpr float qEps            = 1e-6F;
            constexpr float qFreq           = 10000000.0F;
            constexpr std::size_t qRope     = 64;

            std::vector<float> kRaw1(qSeq1 * qIdxDim), kRaw2(qBatch2 * qIdxDim), kNorm(qIdxDim);
            for (std::size_t i = 0; i < kRaw1.size(); ++i)
                kRaw1[i] = 0.25F * std::sin(static_cast<float>(i) * 0.041F + 0.1F);
            for (std::size_t i = 0; i < kRaw2.size(); ++i)
                kRaw2[i] = 0.25F * std::cos(static_cast<float>(i) * 0.053F + 0.2F);
            for (std::size_t i = 0; i < kNorm.size(); ++i)
                kNorm[i] = 0.8F + 0.01F * static_cast<float>(i % 17);

            auto cPool = *cpu.allocate(qMaxPools * qIdxDim * sizeof(std::uint16_t));
            auto gPool = *gpu.allocate(qMaxPools * qIdxDim * sizeof(std::uint16_t));
            auto cRing = *cpu.allocate(16 * qIdxDim * sizeof(float));
            auto gRing = *gpu.allocate(16 * qIdxDim * sizeof(float));
            auto cK1 = uploadFloats(cpu, kRaw1), gK1 = uploadFloats(gpu, kRaw1);
            auto cK2 = uploadFloats(cpu, kRaw2), gK2 = uploadFloats(gpu, kRaw2);
            auto cKN = uploadFloats(cpu, kNorm), gKN = uploadFloats(gpu, kNorm);
            expect(cpu.qsaAppendAndPoolKeys({ cPool, cRing, cK1, cKN, 0, qSeq1, qIdxDim, qCr, 0, qFreq, qRope, qEps })
                        .has_value()
                    && gpu
                        .qsaAppendAndPoolKeys({ gPool, gRing, gK1, gKN, 0, qSeq1, qIdxDim, qCr, 0, qFreq, qRope, qEps })
                        .has_value()
                    && cpu
                        .qsaAppendAndPoolKeys(
                            { cPool, cRing, cK2, cKN, qSeq1, qBatch2, qIdxDim, qCr, 0, qFreq, qRope, qEps })
                        .has_value()
                    && gpu
                        .qsaAppendAndPoolKeys(
                            { gPool, gRing, gK2, gKN, qSeq1, qBatch2, qIdxDim, qCr, 0, qFreq, qRope, qEps })
                        .has_value(),
                "qsaAppendAndPoolKeys multi-chunk ok");

            std::vector<std::uint16_t> cPoolH(qMaxPools * qIdxDim), gPoolH(qMaxPools * qIdxDim);
            expect(cpu.download(cPool, std::as_writable_bytes(std::span(cPoolH))).has_value()
                    && gpu.download(gPool, std::as_writable_bytes(std::span(gPoolH))).has_value(),
                "download QSA pooled cache");
            std::vector<float> cPoolF(cPoolH.size()), gPoolF(gPoolH.size());
            for (std::size_t i = 0; i < cPoolH.size(); ++i) {
                cPoolF[i] = gguf::fp16ToFloat32(cPoolH[i]);
                gPoolF[i] = gguf::fp16ToFloat32(gPoolH[i]);
            }
            checkParity(gPoolF, cPoolF, "qsaAppendAndPoolKeys pool F16 parity", 5e-3F);

            constexpr std::size_t selBatch = 8;
            const std::size_t selPosStart  = 24;
            std::vector<float> idxQ(selBatch * qIdxHeads * qIdxDim);
            for (std::size_t i = 0; i < idxQ.size(); ++i)
                idxQ[i] = 0.2F * std::sin(static_cast<float>(i) * 0.029F - 0.1F);
            auto cIQ = uploadFloats(cpu, idxQ), gIQ = uploadFloats(gpu, idxQ);
            auto cSelIdx = *cpu.allocate(selBatch * qMaxSel * sizeof(std::uint32_t));
            auto gSelIdx = *gpu.allocate(selBatch * qMaxSel * sizeof(std::uint32_t));
            auto cSelCnt = *cpu.allocate(selBatch * sizeof(std::uint32_t));
            auto gSelCnt = *gpu.allocate(selBatch * sizeof(std::uint32_t));
            expect(cpu.qsaScoreAndSelectTopK(
                          { cSelIdx, cSelCnt, cIQ, cPool, selPosStart, selBatch, qIdxHeads, qIdxDim, qCr, qTopK })
                        .has_value()
                    && gpu
                        .qsaScoreAndSelectTopK(
                            { gSelIdx, gSelCnt, gIQ, gPool, selPosStart, selBatch, qIdxHeads, qIdxDim, qCr, qTopK })
                        .has_value(),
                "qsaScoreAndSelectTopK ok");
            std::vector<std::uint32_t> cCnt(selBatch), gCnt(selBatch), cIdx(selBatch * qMaxSel),
                gIdx(selBatch * qMaxSel);
            expect(cpu.download(cSelCnt, std::as_writable_bytes(std::span(cCnt))).has_value()
                    && gpu.download(gSelCnt, std::as_writable_bytes(std::span(gCnt))).has_value()
                    && cpu.download(cSelIdx, std::as_writable_bytes(std::span(cIdx))).has_value()
                    && gpu.download(gSelIdx, std::as_writable_bytes(std::span(gIdx))).has_value(),
                "download QSA top-K selection");
            for (std::size_t t = 0; t < selBatch; ++t) {
                expect(cCnt[t] == gCnt[t], "QSA selected count parity");
                for (std::size_t i = 0; i < cCnt[t]; ++i)
                    expect(cIdx[t * qMaxSel + i] == gIdx[t * qMaxSel + i], "QSA selected index bit-for-bit parity");
            }

            std::vector<float> qAttIn(selBatch * qQHeads * qHD);
            std::vector<float> kAttIn((qSeq1 + qBatch2) * qKVHeads * qHD);
            std::vector<float> vAttIn((qSeq1 + qBatch2) * qKVHeads * qHD);
            for (std::size_t i = 0; i < qAttIn.size(); ++i)
                qAttIn[i] = 0.1F * std::sin(static_cast<float>(i) * 0.017F);
            for (std::size_t i = 0; i < kAttIn.size(); ++i) {
                kAttIn[i] = 0.15F * std::cos(static_cast<float>(i) * 0.019F);
                vAttIn[i] = 0.15F * std::sin(static_cast<float>(i) * 0.023F + 0.4F);
            }
            auto cQA = uploadFloats(cpu, qAttIn), gQA = uploadFloats(gpu, qAttIn);
            auto cKA = uploadFloats(cpu, kAttIn), gKA = uploadFloats(gpu, kAttIn);
            auto cVA = uploadFloats(cpu, vAttIn), gVA = uploadFloats(gpu, vAttIn);
            const float attScale = 1.0F / std::sqrt(static_cast<float>(qHD));
            for (const auto kvType : { compute::KvCacheType::F32, compute::KvCacheType::F16, compute::KvCacheType::Q8_0,
                     compute::KvCacheType::Q4_0 }) {
                const std::size_t rowBytes = compute::kvCacheRowBytes(kvType, qKVHeads * qHD);
                auto cKC                   = *cpu.allocate((qSeq1 + qBatch2) * rowBytes),
                     cVC                   = *cpu.allocate((qSeq1 + qBatch2) * rowBytes);
                auto gKC                   = *gpu.allocate((qSeq1 + qBatch2) * rowBytes),
                     gVC                   = *gpu.allocate((qSeq1 + qBatch2) * rowBytes);
                auto cOB                   = *cpu.allocate(selBatch * qQHeads * qHD * sizeof(float)),
                     gOB                   = *gpu.allocate(selBatch * qQHeads * qHD * sizeof(float));
                auto cOS                   = *cpu.allocate(qQHeads * qHD * sizeof(float)),
                     gOS                   = *gpu.allocate(qQHeads * qHD * sizeof(float));
                expect(cpu.kvCacheAppendBatch({ cKC, cVC, cKA, cVA, 0, qKVHeads * qHD, qSeq1 + qBatch2, kvType })
                            .has_value()
                        && gpu.kvCacheAppendBatch({ gKC, gVC, gKA, gVA, 0, qKVHeads * qHD, qSeq1 + qBatch2, kvType })
                            .has_value(),
                    "QSA init KV caches");
                expect(cpu.gqaAttentionBatchSparse({ cOB, cQA, cKC, cVC, cSelIdx, cSelCnt, qMaxSel, qQHeads, qKVHeads,
                                                       qHD, selBatch, attScale, kvType })
                            .has_value()
                        && gpu
                            .gqaAttentionBatchSparse({ gOB, gQA, gKC, gVC, gSelIdx, gSelCnt, qMaxSel, qQHeads, qKVHeads,
                                qHD, selBatch, attScale, kvType })
                            .has_value(),
                    "gqaAttentionBatchSparse ok");
                checkParity(downloadFloats(gpu, gOB, selBatch * qQHeads * qHD),
                    downloadFloats(cpu, cOB, selBatch * qQHeads * qHD), "gqaAttentionBatchSparse parity",
                    kvType == compute::KvCacheType::Q4_0 ? 5e-2F : 5e-3F);
                expect(cpu.gqaAttentionSparse({ cOS, cQA, cKC, cVC, cSelIdx, cSelCnt, qQHeads, qKVHeads, qHD, qMaxSel,
                                                  attScale, kvType })
                            .has_value()
                        && gpu
                            .gqaAttentionSparse({ gOS, gQA, gKC, gVC, gSelIdx, gSelCnt, qQHeads, qKVHeads, qHD, qMaxSel,
                                attScale, kvType })
                            .has_value(),
                    "gqaAttentionSparse ok");
                checkParity(downloadFloats(gpu, gOS, qQHeads * qHD), downloadFloats(cpu, cOS, qQHeads * qHD),
                    "gqaAttentionSparse parity", kvType == compute::KvCacheType::Q4_0 ? 5e-2F : 5e-3F);
                for (auto id : { cKC, cVC, cOB, cOS })
                    (void)cpu.free(id);
                for (auto id : { gKC, gVC, gOB, gOS })
                    (void)gpu.free(id);
            }
            for (auto id : { cPool, cRing, cK1, cK2, cKN, cIQ, cSelIdx, cSelCnt, cQA, cKA, cVA })
                (void)cpu.free(id);
            for (auto id : { gPool, gRing, gK1, gK2, gKN, gIQ, gSelIdx, gSelCnt, gQA, gKA, gVA })
                (void)gpu.free(id);
        }

        // Optimization B: QSA Wave32 decode (batch=1), multi-tile WMMA prefill (batch=40, maxPools=72,
        // causal skip), and groupSize=8 (n_waves=8) shared-LDS gqaAttentionBatchSparse parity.
        {
            constexpr std::size_t bIdxDim   = 128;
            constexpr std::size_t bIdxHeads = 4;
            constexpr std::size_t bCr       = 4;
            constexpr std::size_t bTopK     = 32;
            constexpr std::size_t bTopPools = bTopK / bCr;
            constexpr std::size_t bMaxSel   = bTopPools * bCr + (bCr - 1);
            constexpr std::size_t bSeq      = 288; // 72 pools
            constexpr std::size_t bMaxPools = bSeq / bCr;
            constexpr std::size_t bQHeads   = 8;
            constexpr std::size_t bKVHeads  = 1;
            constexpr std::size_t bHD       = 256;

            std::vector<float> bPoolF(bMaxPools * bIdxDim);
            std::vector<std::uint16_t> bPoolH(bPoolF.size());
            for (std::size_t i = 0; i < bPoolF.size(); ++i) {
                bPoolF[i] = 0.2F * std::sin(static_cast<float>(i) * 0.031F + 0.13F);
                bPoolH[i] = gguf::float32ToFp16(bPoolF[i]);
            }
            auto cBPool = *cpu.allocate(bPoolH.size() * sizeof(std::uint16_t));
            auto gBPool = *gpu.allocate(bPoolH.size() * sizeof(std::uint16_t));
            expect(cpu.upload(cBPool, std::as_bytes(std::span(bPoolH))).has_value()
                    && gpu.upload(gBPool, std::as_bytes(std::span(bPoolH))).has_value(),
                "upload QSA Opt-B pooled cache");

            // 1) batch = 1 (exercises herald_amd_gfx1200_qsa_score_pools_wave32)
            std::vector<float> bQ1(bIdxHeads * bIdxDim);
            for (std::size_t i = 0; i < bQ1.size(); ++i)
                bQ1[i] = 0.25F * std::cos(static_cast<float>(i) * 0.047F - 0.2F);
            auto cBQ1 = uploadFloats(cpu, bQ1), gBQ1 = uploadFloats(gpu, bQ1);
            auto cBI1 = *cpu.allocate(bMaxSel * sizeof(std::uint32_t)),
                 gBI1 = *gpu.allocate(bMaxSel * sizeof(std::uint32_t));
            auto cBC1 = *cpu.allocate(sizeof(std::uint32_t)), gBC1 = *gpu.allocate(sizeof(std::uint32_t));
            expect(cpu.qsaScoreAndSelectTopK({ cBI1, cBC1, cBQ1, cBPool, 127, 1, bIdxHeads, bIdxDim, bCr, bTopK })
                        .has_value()
                    && gpu.qsaScoreAndSelectTopK({ gBI1, gBC1, gBQ1, gBPool, 127, 1, bIdxHeads, bIdxDim, bCr, bTopK })
                        .has_value(),
                "QSA Wave32 batch=1 ok");
            std::vector<std::uint32_t> cC1(1), gC1(1), cI1(bMaxSel), gI1(bMaxSel);
            expect(cpu.download(cBC1, std::as_writable_bytes(std::span(cC1))).has_value()
                    && gpu.download(gBC1, std::as_writable_bytes(std::span(gC1))).has_value()
                    && cpu.download(cBI1, std::as_writable_bytes(std::span(cI1))).has_value()
                    && gpu.download(gBI1, std::as_writable_bytes(std::span(gI1))).has_value(),
                "download QSA Wave32 batch=1");
            expect(cC1[0] == gC1[0], "QSA Wave32 batch=1 count parity");
            for (std::size_t i = 0; i < cC1[0]; ++i)
                expect(cI1[i] == gI1[i], "QSA Wave32 batch=1 index parity");

            // 2) batch = 40, posStart = 248 (maxPools = 72, multi-tile BT=32+8, BP=64+8, causal skip)
            constexpr std::size_t bBatch    = 40;
            constexpr std::size_t bPosStart = 248;
            std::vector<float> bQ40(bBatch * bIdxHeads * bIdxDim);
            for (std::size_t i = 0; i < bQ40.size(); ++i)
                bQ40[i] = 0.22F * std::sin(static_cast<float>(i) * 0.019F + 0.37F);
            auto cBQ40 = uploadFloats(cpu, bQ40), gBQ40 = uploadFloats(gpu, bQ40);
            auto cBI40 = *cpu.allocate(bBatch * bMaxSel * sizeof(std::uint32_t)),
                 gBI40 = *gpu.allocate(bBatch * bMaxSel * sizeof(std::uint32_t));
            auto cBC40 = *cpu.allocate(bBatch * sizeof(std::uint32_t)),
                 gBC40 = *gpu.allocate(bBatch * sizeof(std::uint32_t));
            expect(cpu.qsaScoreAndSelectTopK(
                          { cBI40, cBC40, cBQ40, cBPool, bPosStart, bBatch, bIdxHeads, bIdxDim, bCr, bTopK })
                        .has_value()
                    && gpu
                        .qsaScoreAndSelectTopK(
                            { gBI40, gBC40, gBQ40, gBPool, bPosStart, bBatch, bIdxHeads, bIdxDim, bCr, bTopK })
                        .has_value(),
                "QSA WMMA batch=40 ok");
            std::vector<std::uint32_t> cC40(bBatch), gC40(bBatch), cI40(bBatch * bMaxSel), gI40(bBatch * bMaxSel);
            expect(cpu.download(cBC40, std::as_writable_bytes(std::span(cC40))).has_value()
                    && gpu.download(gBC40, std::as_writable_bytes(std::span(gC40))).has_value()
                    && cpu.download(cBI40, std::as_writable_bytes(std::span(cI40))).has_value()
                    && gpu.download(gBI40, std::as_writable_bytes(std::span(gI40))).has_value(),
                "download QSA WMMA batch=40");
            for (std::size_t t = 0; t < bBatch; ++t) {
                expect(cC40[t] == gC40[t], "QSA WMMA batch=40 count parity");
                for (std::size_t i = 0; i < cC40[t]; ++i)
                    expect(cI40[t * bMaxSel + i] == gI40[t * bMaxSel + i], "QSA WMMA batch=40 index parity");
            }

            // 3) groupSize = 8 (n_waves = 8 shared-LDS path in gqaAttentionBatchSparse) on F32 and Q4_0
            constexpr std::size_t bABatch = 4;
            std::vector<float> bQA(bABatch * bQHeads * bHD);
            std::vector<float> bKA(bSeq * bKVHeads * bHD);
            std::vector<float> bVA(bSeq * bKVHeads * bHD);
            for (std::size_t i = 0; i < bQA.size(); ++i)
                bQA[i] = 0.1F * std::sin(static_cast<float>(i) * 0.013F);
            for (std::size_t i = 0; i < bKA.size(); ++i) {
                bKA[i] = 0.15F * std::cos(static_cast<float>(i) * 0.017F);
                bVA[i] = 0.15F * std::sin(static_cast<float>(i) * 0.021F + 0.3F);
            }
            auto cBQA = uploadFloats(cpu, bQA), gBQA = uploadFloats(gpu, bQA);
            auto cBKA = uploadFloats(cpu, bKA), gBKA = uploadFloats(gpu, bKA);
            auto cBVA = uploadFloats(cpu, bVA), gBVA = uploadFloats(gpu, bVA);
            const float bScale = 1.0F / std::sqrt(static_cast<float>(bHD));
            for (const auto kvType : { compute::KvCacheType::F32, compute::KvCacheType::F16, compute::KvCacheType::Q8_0,
                     compute::KvCacheType::Q4_0 }) {
                const std::size_t rb = compute::kvCacheRowBytes(kvType, bKVHeads * bHD);
                auto cKC = *cpu.allocate(bSeq * rb), cVC = *cpu.allocate(bSeq * rb);
                auto gKC = *gpu.allocate(bSeq * rb), gVC = *gpu.allocate(bSeq * rb);
                auto cOB = *cpu.allocate(bABatch * bQHeads * bHD * sizeof(float)),
                     gOB = *gpu.allocate(bABatch * bQHeads * bHD * sizeof(float));
                expect(cpu.kvCacheAppendBatch({ cKC, cVC, cBKA, cBVA, 0, bKVHeads * bHD, bSeq, kvType }).has_value()
                        && gpu.kvCacheAppendBatch({ gKC, gVC, gBKA, gBVA, 0, bKVHeads * bHD, bSeq, kvType }).has_value()
                        && cpu
                            .gqaAttentionBatchSparse({ cOB, cBQA, cKC, cVC, cBI40, cBC40, bMaxSel, bQHeads, bKVHeads,
                                bHD, bABatch, bScale, kvType })
                            .has_value()
                        && gpu
                            .gqaAttentionBatchSparse({ gOB, gBQA, gKC, gVC, gBI40, gBC40, bMaxSel, bQHeads, bKVHeads,
                                bHD, bABatch, bScale, kvType })
                            .has_value(),
                    "QSA groupSize=8 gqaAttentionBatchSparse ok");
                checkParity(downloadFloats(gpu, gOB, bABatch * bQHeads * bHD),
                    downloadFloats(cpu, cOB, bABatch * bQHeads * bHD), "QSA groupSize=8 gqaAttentionBatchSparse parity",
                    kvType == compute::KvCacheType::Q4_0 ? 5e-2F : 5e-3F);
                for (auto id : { cKC, cVC, cOB })
                    (void)cpu.free(id);
                for (auto id : { gKC, gVC, gOB })
                    (void)gpu.free(id);
            }

            for (auto id : { cBPool, cBQ1, cBI1, cBC1, cBQ40, cBI40, cBC40, cBQA, cBKA, cBVA })
                (void)cpu.free(id);
            for (auto id : { gBPool, gBQ1, gBI1, gBC1, gBQ40, gBI40, gBC40, gBQA, gBKA, gBVA })
                (void)gpu.free(id);
        }

        // Optimization C: matMatQ80 small-batch RDNA 4 override (B = 2, 4, 8, 12) + pinned upload/download round-trip.
        {
            constexpr std::size_t qRows = 67;
            constexpr std::size_t qCols = 256;
            constexpr std::size_t qMaxB = 12;
            const std::size_t qBlocks   = qRows * (qCols / 32);
            std::vector<gguf::BlockQ80> qW(qBlocks);
            for (std::size_t b = 0; b < qBlocks; ++b) {
                qW[b].d = 0x2C00U;
                for (std::size_t j = 0; j < 32; ++j)
                    qW[b].qs[j] = static_cast<std::int8_t>(static_cast<int>((b * 7U + j * 13U) % 63U) - 31);
            }
            std::vector<float> qX(qMaxB * qCols);
            for (std::size_t i = 0; i < qX.size(); ++i)
                qX[i] = 0.05F * std::sin(static_cast<float>(i) * 0.023F + 0.17F);
            auto cQW = *cpu.allocate(qW.size() * sizeof(gguf::BlockQ80));
            auto gQW = *gpu.allocate(qW.size() * sizeof(gguf::BlockQ80));
            auto cQX = uploadFloats(cpu, qX), gQX = uploadFloats(gpu, qX);
            auto cQO = *cpu.allocate(qMaxB * qRows * sizeof(float));
            auto gQO = *gpu.allocate(qMaxB * qRows * sizeof(float));
            expect(cpu.upload(cQW, std::as_bytes(std::span(qW))).has_value()
                    && gpu.upload(gQW, std::as_bytes(std::span(qW))).has_value(),
                "upload Opt-C Q8_0 weights");
            for (const std::size_t qb :
                { std::size_t { 2 }, std::size_t { 4 }, std::size_t { 8 }, std::size_t { 12 } }) {
                expect(cpu.matMatQ80({ cQO, cQW, cQX, qRows, qCols, qb }).has_value()
                        && gpu.matMatQ80({ gQO, gQW, gQX, qRows, qCols, qb }).has_value(),
                    "Opt-C matMatQ80 ok");
                checkParity(downloadFloats(gpu, gQO, qb * qRows), downloadFloats(cpu, cQO, qb * qRows),
                    "Opt-C matMatQ80 parity", 5e-3F);
            }
            for (auto id : { cQW, cQX, cQO })
                (void)cpu.free(id);
            for (auto id : { gQW, gQX, gQO })
                (void)gpu.free(id);

            // Pinned staging round-trip (64 B, 8 KiB, 4 MiB) + non-zero offset check.
            for (const std::size_t nBytes :
                { std::size_t { 64 }, std::size_t { 8192 }, std::size_t { 4ULL * 1024ULL * 1024ULL } }) {
                std::vector<std::byte> srcBytes(nBytes), dstBytes(nBytes, std::byte { 0 });
                for (std::size_t i = 0; i < nBytes; ++i)
                    srcBytes[i] = static_cast<std::byte>((i * 37U + 13U) & 0xFFU);
                auto devBuf = *gpu.allocate(nBytes + 64);
                expect(gpu.upload(devBuf, srcBytes, 64).has_value() && gpu.download(devBuf, dstBytes, 64).has_value(),
                    "pinned staging upload/download ok");
                expect(dstBytes == srcBytes, "pinned staging byte-for-byte parity");
                (void)gpu.free(devBuf);
            }
        }
    }

    // Regression: DeviceTopologyInfo, gatedDeltaNetBatchSnap (13-arg ABI, headDim=128, batch=2..4),
    // dual-queue async copyBuffer with offsets, native F16 matVec/matMat, on-device PLE, hcUpCombine,
    // and tiered VRAM+PinnedHostZeroCopy MoE remap parity (REQ-008, REQ-019, COMP-001..003, OCL-001..005).
    {
        const auto topo = gpu.deviceTopology();
        expect(topo.totalMemBytes > 0, "deviceTopology reports totalMemBytes > 0");

        // A. gatedDeltaNetBatchSnap parity (headDim=128, batch=2..8).
        const std::size_t gdnHeads      = 2;
        const std::size_t gdnDim        = 128;
        const std::size_t gdnStateElems = gdnHeads * gdnDim * gdnDim;
        for (std::size_t b = 2; b <= 8; ++b) {
            const std::size_t vecElems = b * gdnHeads * gdnDim;
            std::vector<float> initState(gdnStateElems, 0.0F);
            for (std::size_t i = 0; i < gdnStateElems; ++i)
                initState[i] = 0.01F * static_cast<float>(static_cast<int>(i % 17) - 8);
            std::vector<float> q(vecElems), k(vecElems), v(vecElems), dec(b * gdnHeads), bet(b * gdnHeads);
            for (std::size_t i = 0; i < vecElems; ++i) {
                q[i] = 0.05F * static_cast<float>(static_cast<int>(i % 11) - 5);
                k[i] = 0.04F * static_cast<float>(static_cast<int>((i + 3) % 13) - 6);
                v[i] = 0.06F * static_cast<float>(static_cast<int>((i + 5) % 9) - 4);
            }
            for (std::size_t i = 0; i < b * gdnHeads; ++i) {
                dec[i] = 0.9F - 0.02F * static_cast<float>(i);
                bet[i] = 0.25F + 0.03F * static_cast<float>(i);
            }
            auto cState = uploadFloats(cpu, initState);
            auto gState = uploadFloats(gpu, initState);
            auto cOut   = *cpu.allocate(vecElems * sizeof(float));
            auto gOut   = *gpu.allocate(vecElems * sizeof(float));
            auto cQ     = uploadFloats(cpu, q);
            auto cK     = uploadFloats(cpu, k);
            auto cV     = uploadFloats(cpu, v);
            auto cDec   = uploadFloats(cpu, dec);
            auto cBet   = uploadFloats(cpu, bet);
            auto gQ     = uploadFloats(gpu, q);
            auto gK     = uploadFloats(gpu, k);
            auto gV     = uploadFloats(gpu, v);
            auto gDec   = uploadFloats(gpu, dec);
            auto gBet   = uploadFloats(gpu, bet);
            std::vector<compute::BufferId> cSnaps, gSnaps;
            for (std::size_t s = 0; s < b - 1; ++s) {
                cSnaps.push_back(*cpu.allocate(gdnStateElems * sizeof(float)));
                gSnaps.push_back(*gpu.allocate(gdnStateElems * sizeof(float)));
            }
            expect(cpu.gatedDeltaNetBatchSnap({ cOut, cState, cQ, cK, cV, cDec, cBet, cSnaps, gdnHeads, gdnDim, b })
                        .has_value()
                    && gpu.gatedDeltaNetBatchSnap({ gOut, gState, gQ, gK, gV, gDec, gBet, gSnaps, gdnHeads, gdnDim, b })
                        .has_value(),
                "gatedDeltaNetBatchSnap dispatch succeeds");
            const auto co = downloadFloats(cpu, cOut, vecElems);
            const auto go = downloadFloats(gpu, gOut, vecElems);
            for (std::size_t i = 0; i < vecElems; ++i)
                expect(approx(co[i], go[i], 2e-3F), "gatedDeltaNetBatchSnap out parity");
            const auto cs = downloadFloats(cpu, cState, gdnStateElems);
            const auto gs = downloadFloats(gpu, gState, gdnStateElems);
            for (std::size_t i = 0; i < gdnStateElems; i += 64)
                expect(approx(cs[i], gs[i], 2e-3F), "gatedDeltaNetBatchSnap final state parity");
            for (std::size_t s = 0; s < b - 1; ++s) {
                const auto csn = downloadFloats(cpu, cSnaps[s], gdnStateElems);
                const auto gsn = downloadFloats(gpu, gSnaps[s], gdnStateElems);
                for (std::size_t i = 0; i < gdnStateElems; i += 64)
                    expect(approx(csn[i], gsn[i], 2e-3F), "gatedDeltaNetBatchSnap snapshot parity");
                (void)cpu.free(cSnaps[s]);
                (void)gpu.free(gSnaps[s]);
            }
            for (auto id : { cState, cOut, cQ, cK, cV, cDec, cBet })
                (void)cpu.free(id);
            for (auto id : { gState, gOut, gQ, gK, gV, gDec, gBet })
                (void)gpu.free(id);
        }

        // B. Dual-queue async copyBuffer with non-zero offsets & fence lifecycle.
        {
            const std::vector<float> aSrc { 1.0F, 2.0F, 3.0F, 4.0F };
            auto gSrc = uploadFloats(gpu, aSrc);
            auto gDst = uploadFloats(gpu, { 0.0F, 0.0F, 0.0F, 0.0F });
            auto cf   = gpu.recordComputeFence();
            expect(cf.has_value(), "recordComputeFence ok");
            auto tf = gpu.copyBufferAsyncOnTransferQueue(
                { gDst, gSrc, 1 * sizeof(float), 2 * sizeof(float), 2 * sizeof(float), *cf });
            expect(tf.has_value(), "copyBufferAsyncOnTransferQueue ok");
            expect(gpu.enqueueComputeWait(*tf).has_value(), "enqueueComputeWait ok");
            expect(gpu.waitFence(*tf).has_value(), "waitFence ok");
            gpu.releaseFence(*tf);
            gpu.releaseFence(*cf);
            const auto got = downloadFloats(gpu, gDst, 4);
            expect(approx(got[0], 0.0F) && approx(got[1], 3.0F) && approx(got[2], 4.0F) && approx(got[3], 0.0F),
                "copyBufferAsyncOnTransferQueue offset parity");
            (void)gpu.free(gSrc);
            (void)gpu.free(gDst);
        }

        // C. Native F16 matVecF16 / matMatF16 parity.
        {
            const std::size_t rows  = 4;
            const std::size_t cols  = 8;
            const std::size_t batch = 2;
            std::vector<float> wF32(rows * cols);
            std::vector<std::uint16_t> wF16(rows * cols);
            std::vector<float> x(batch * cols);
            for (std::size_t i = 0; i < rows * cols; ++i) {
                wF32[i] = 0.25F * static_cast<float>(static_cast<int>(i % 7) - 3);
                wF16[i] = gguf::float32ToFp16(wF32[i]);
            }
            for (std::size_t i = 0; i < batch * cols; ++i)
                x[i] = 0.5F * static_cast<float>(static_cast<int>(i % 5) - 2);
            auto gw = *gpu.allocate(wF16.size() * sizeof(std::uint16_t));
            expect(gpu.upload(gw, std::as_bytes(std::span(wF16))).has_value(), "upload F16 weights");
            auto gx  = uploadFloats(gpu, x);
            auto gmv = *gpu.allocate(rows * sizeof(float));
            auto gmm = *gpu.allocate(batch * rows * sizeof(float));
            expect(gpu.matVecF16(gmv, gw, gx, rows, cols).has_value(), "matVecF16 dispatch ok");
            expect(gpu.matMatF16({ gmm, gw, gx, rows, cols, batch }).has_value(), "matMatF16 dispatch ok");
            const auto gotMv = downloadFloats(gpu, gmv, rows);
            const auto gotMm = downloadFloats(gpu, gmm, batch * rows);
            for (std::size_t t = 0; t < batch; ++t) {
                for (std::size_t r = 0; r < rows; ++r) {
                    float ref = 0.0F;
                    for (std::size_t c = 0; c < cols; ++c)
                        ref += wF32[r * cols + c] * x[t * cols + c];
                    if (t == 0)
                        expect(approx(gotMv[r], ref, 1e-2F), "matVecF16 parity");
                    expect(approx(gotMm[t * rows + r], ref, 1e-2F), "matMatF16 parity");
                }
            }
            (void)gpu.free(gw);
            (void)gpu.free(gx);
            (void)gpu.free(gmv);
            (void)gpu.free(gmm);
        }

        // C2. Native RDNA4 WMMA matMatF16 parity (batch >= 16, cols % 16 == 0).
        {
            const std::size_t rows  = 128;
            const std::size_t cols  = 64;
            const std::size_t batch = 32;
            std::vector<float> wF32(rows * cols);
            std::vector<std::uint16_t> wF16(rows * cols);
            std::vector<float> x(batch * cols);
            for (std::size_t i = 0; i < rows * cols; ++i) {
                wF32[i] = 0.05F * static_cast<float>(static_cast<int>(i % 13) - 6);
                wF16[i] = gguf::float32ToFp16(wF32[i]);
                wF32[i] = gguf::fp16ToFloat32(wF16[i]);
            }
            for (std::size_t i = 0; i < batch * cols; ++i)
                x[i] = 0.1F * static_cast<float>(static_cast<int>(i % 11) - 5);
            auto gw  = *gpu.allocate(wF16.size() * sizeof(std::uint16_t));
            auto gx  = uploadFloats(gpu, x);
            auto gmm = *gpu.allocate(batch * rows * sizeof(float));
            expect(gpu.upload(gw, std::as_bytes(std::span(wF16))).has_value(), "gpu upload WMMA F16 weights");
            expect(gpu.matMatF16({ gmm, gw, gx, rows, cols, batch }).has_value(), "gpu WMMA matMatF16 ok");
            const auto gm = downloadFloats(gpu, gmm, batch * rows);
            for (std::size_t t = 0; t < batch; ++t) {
                for (std::size_t r = 0; r < rows; ++r) {
                    float ref = 0.0F;
                    for (std::size_t c = 0; c < cols; ++c)
                        ref += wF32[r * cols + c] * x[t * cols + c];
                    expect(approx(gm[t * rows + r], ref, 1e-2F), "WMMA matMatF16 parity");
                }
            }
            for (auto id : { gw, gx, gmm })
                (void)gpu.free(id);
        }

        // C3. Fused hcUpCombine parity (mean across hcCount streams).
        {
            const std::size_t hcCount   = 4;
            const std::size_t hiddenDim = 64;
            const std::size_t loDim     = 32;
            const std::size_t loStride  = 36;
            const std::size_t batch     = 3;
            std::vector<float> resHc(batch * hcCount * hiddenDim);
            std::vector<std::uint16_t> upW(hcCount * hiddenDim * loDim);
            std::vector<float> loAct(batch * loStride, 0.0F);
            for (std::size_t i = 0; i < resHc.size(); ++i)
                resHc[i] = 0.2F * static_cast<float>(static_cast<int>(i % 9) - 4);
            for (std::size_t i = 0; i < upW.size(); ++i)
                upW[i] = gguf::float32ToFp16(0.05F * static_cast<float>(static_cast<int>(i % 7) - 3));
            for (std::size_t t = 0; t < batch; ++t) {
                for (std::size_t j = 0; j < loDim; ++j)
                    loAct[t * loStride + j] = 0.15F * static_cast<float>(static_cast<int>((t * 5 + j) % 7) - 3);
            }
            auto cRes = uploadFloats(cpu, resHc);
            auto cW   = *cpu.allocate(upW.size() * sizeof(std::uint16_t));
            auto cLo  = uploadFloats(cpu, loAct);
            auto cOut = *cpu.allocate(batch * hiddenDim * sizeof(float));
            expect(cpu.upload(cW, std::as_bytes(std::span(upW))).has_value(), "cpu upload hcUpCombine W");
            expect(cpu.hcUpCombine({ cOut, cRes, cW, cLo, hcCount, hiddenDim, loDim, loStride, batch }).has_value(),
                "cpu hcUpCombine ok");
            auto gRes = uploadFloats(gpu, resHc);
            auto gW   = *gpu.allocate(upW.size() * sizeof(std::uint16_t));
            auto gLo  = uploadFloats(gpu, loAct);
            auto gOut = *gpu.allocate(batch * hiddenDim * sizeof(float));
            expect(gpu.upload(gW, std::as_bytes(std::span(upW))).has_value(), "gpu upload hcUpCombine W");
            expect(gpu.hcUpCombine({ gOut, gRes, gW, gLo, hcCount, hiddenDim, loDim, loStride, batch }).has_value(),
                "gpu hcUpCombine ok");
            const auto co = downloadFloats(cpu, cOut, batch * hiddenDim);
            const auto go = downloadFloats(gpu, gOut, batch * hiddenDim);
            for (std::size_t i = 0; i < batch * hiddenDim; ++i)
                expect(approx(co[i], go[i], 2e-3F), "hcUpCombine parity");
            for (auto id : { cRes, cW, cLo, cOut })
                (void)cpu.free(id);
            for (auto id : { gRes, gW, gLo, gOut })
                (void)gpu.free(id);
        }

        // C4. Fused headRmsNormSigmoidMul, fusedSwiGluQ5K/Q6K, and exact Qwen4 PLE parity.
        {
            const std::size_t nHeads = 4;
            const std::size_t hDim   = 64;
            std::vector<float> src(nHeads * hDim);
            std::vector<float> gate(nHeads * hDim);
            std::vector<float> w(hDim);
            for (std::size_t i = 0; i < src.size(); ++i) {
                src[i]  = 0.25F * static_cast<float>(static_cast<int>(i % 11) - 5);
                gate[i] = 0.1F * static_cast<float>(static_cast<int>(i % 9) - 4);
            }
            for (std::size_t i = 0; i < w.size(); ++i)
                w[i] = 0.5F + 0.01F * static_cast<float>(i % 7);
            auto cSrc  = uploadFloats(cpu, src);
            auto cGate = uploadFloats(cpu, gate);
            auto cW    = uploadFloats(cpu, w);
            auto cDst  = *cpu.allocate(src.size() * sizeof(float));
            expect(cpu.headRmsNormSigmoidMul({ cDst, cSrc, cGate, cW, nHeads, hDim, 1e-6F }).has_value(),
                "cpu headRmsNormSigmoidMul ok");
            auto gSrc  = uploadFloats(gpu, src);
            auto gGate = uploadFloats(gpu, gate);
            auto gW    = uploadFloats(gpu, w);
            auto gDst  = *gpu.allocate(src.size() * sizeof(float));
            expect(gpu.headRmsNormSigmoidMul({ gDst, gSrc, gGate, gW, nHeads, hDim, 1e-6F }).has_value(),
                "gpu headRmsNormSigmoidMul ok");
            const auto co = downloadFloats(cpu, cDst, src.size());
            const auto go = downloadFloats(gpu, gDst, src.size());
            for (std::size_t i = 0; i < co.size(); ++i)
                expect(approx(co[i], go[i], 1e-3F), "headRmsNormSigmoidMul parity");
            for (auto id : { cSrc, cGate, cW, cDst })
                (void)cpu.free(id);
            for (auto id : { gSrc, gGate, gW, gDst })
                (void)gpu.free(id);
        }
        {
            const std::size_t rows = 4;
            const std::size_t cols = 256;
            const std::uint16_t dH = gguf::float32ToFp16(0.25F);
            std::vector<float> x(cols, 0.5F);
            for (std::size_t i = 0; i < cols; ++i)
                x[i] = 0.05F * static_cast<float>(static_cast<int>(i % 7) - 3);
            // Q5_K
            {
                std::vector<std::uint8_t> wg(rows * 176ULL, 0);
                std::vector<std::uint8_t> wu(rows * 176ULL, 0);
                for (std::size_t r = 0; r < rows; ++r) {
                    std::memcpy(wg.data() + r * 176ULL, &dH, 2);
                    std::memcpy(wu.data() + r * 176ULL, &dH, 2);
                    wg[r * 176ULL + 4]      = 1;
                    wu[r * 176ULL + 4]      = 2;
                    wg[r * 176ULL + 48 + r] = 0x23;
                    wu[r * 176ULL + 48 + r] = 0x15;
                }
                auto cG = *cpu.allocate(wg.size());
                auto cU = *cpu.allocate(wu.size());
                auto cX = uploadFloats(cpu, x);
                auto cO = *cpu.allocate(rows * sizeof(float));
                expect(cpu.upload(cG, std::as_bytes(std::span(wg))).has_value()
                        && cpu.upload(cU, std::as_bytes(std::span(wu))).has_value(),
                    "cpu q5k upload");
                expect(cpu.fusedSwiGluQ5K({ cO, cG, cU, cX, rows, cols }).has_value(), "cpu fusedSwiGluQ5K ok");
                auto gG = *gpu.allocate(wg.size());
                auto gU = *gpu.allocate(wu.size());
                auto gX = uploadFloats(gpu, x);
                auto gO = *gpu.allocate(rows * sizeof(float));
                expect(gpu.upload(gG, std::as_bytes(std::span(wg))).has_value()
                        && gpu.upload(gU, std::as_bytes(std::span(wu))).has_value(),
                    "gpu q5k upload");
                expect(gpu.fusedSwiGluQ5K({ gO, gG, gU, gX, rows, cols }).has_value(), "gpu fusedSwiGluQ5K ok");
                const auto co = downloadFloats(cpu, cO, rows);
                const auto go = downloadFloats(gpu, gO, rows);
                for (std::size_t r = 0; r < rows; ++r)
                    expect(approx(co[r], go[r], 1e-3F), "fusedSwiGluQ5K parity");
                for (auto id : { cG, cU, cX, cO })
                    (void)cpu.free(id);
                for (auto id : { gG, gU, gX, gO })
                    (void)gpu.free(id);
            }
            // Q6_K
            {
                std::vector<std::uint8_t> wg(rows * 210ULL, 0);
                std::vector<std::uint8_t> wu(rows * 210ULL, 0);
                for (std::size_t r = 0; r < rows; ++r) {
                    std::memcpy(wg.data() + r * 210ULL + 208, &dH, 2);
                    std::memcpy(wu.data() + r * 210ULL + 208, &dH, 2);
                    wg[r * 210ULL + 192] = 1;
                    wu[r * 210ULL + 192] = 2;
                    wg[r * 210ULL + r]   = 0x35;
                    wu[r * 210ULL + r]   = 0x19;
                }
                auto cG = *cpu.allocate(wg.size());
                auto cU = *cpu.allocate(wu.size());
                auto cX = uploadFloats(cpu, x);
                auto cO = *cpu.allocate(rows * sizeof(float));
                expect(cpu.upload(cG, std::as_bytes(std::span(wg))).has_value()
                        && cpu.upload(cU, std::as_bytes(std::span(wu))).has_value(),
                    "cpu q6k upload");
                expect(cpu.fusedSwiGluQ6K({ cO, cG, cU, cX, rows, cols }).has_value(), "cpu fusedSwiGluQ6K ok");
                auto gG = *gpu.allocate(wg.size());
                auto gU = *gpu.allocate(wu.size());
                auto gX = uploadFloats(gpu, x);
                auto gO = *gpu.allocate(rows * sizeof(float));
                expect(gpu.upload(gG, std::as_bytes(std::span(wg))).has_value()
                        && gpu.upload(gU, std::as_bytes(std::span(wu))).has_value(),
                    "gpu q6k upload");
                expect(gpu.fusedSwiGluQ6K({ gO, gG, gU, gX, rows, cols }).has_value(), "gpu fusedSwiGluQ6K ok");
                const auto co = downloadFloats(cpu, cO, rows);
                const auto go = downloadFloats(gpu, gO, rows);
                for (std::size_t r = 0; r < rows; ++r)
                    expect(approx(co[r], go[r], 1e-3F), "fusedSwiGluQ6K parity");
                for (auto id : { cG, cU, cX, cO })
                    (void)cpu.free(id);
                for (auto id : { gG, gU, gX, gO })
                    (void)gpu.free(id);
            }
            // Q8_0 fused SwiGLU (512x2048) + matVecQ80 split-K (260x2048) and 4-row packed (2048x256, 4096x2048)
            {
                const std::size_t sgRows = 512;
                const std::size_t sgCols = 2048;
                const std::size_t bpr    = sgCols / 32;
                std::vector<std::uint8_t> wg(sgRows * bpr * 34ULL, 0);
                std::vector<std::uint8_t> wu(sgRows * bpr * 34ULL, 0);
                std::vector<float> xv(sgCols);
                for (std::size_t i = 0; i < sgCols; ++i)
                    xv[i] = 0.03F * static_cast<float>(static_cast<int>(i % 13) - 6);
                const std::uint16_t dH0 = gguf::float32ToFp16(0.01F);
                const std::uint16_t dH1 = gguf::float32ToFp16(0.015F);
                for (std::size_t r = 0; r < sgRows; ++r) {
                    for (std::size_t b = 0; b < bpr; ++b) {
                        const std::size_t off = (r * bpr + b) * 34ULL;
                        std::memcpy(wg.data() + off, &dH0, 2);
                        std::memcpy(wu.data() + off, &dH1, 2);
                        for (std::size_t j = 0; j < 32; ++j) {
                            wg[off + 2 + j] = static_cast<std::uint8_t>(
                                static_cast<std::int8_t>(static_cast<int>((r + b + j) % 15) - 7));
                            wu[off + 2 + j] = static_cast<std::uint8_t>(
                                static_cast<std::int8_t>(static_cast<int>((r * 3 + b + j) % 13) - 6));
                        }
                    }
                }
                auto cG = *cpu.allocate(wg.size());
                auto cU = *cpu.allocate(wu.size());
                auto cX = uploadFloats(cpu, xv);
                auto cO = *cpu.allocate(sgRows * sizeof(float));
                expect(cpu.upload(cG, std::as_bytes(std::span(wg))).has_value()
                        && cpu.upload(cU, std::as_bytes(std::span(wu))).has_value(),
                    "cpu q80 sg upload");
                expect(cpu.fusedSwiGluQ80({ cO, cG, cU, cX, sgRows, sgCols }).has_value(), "cpu fusedSwiGluQ80 ok");
                auto gG = *gpu.allocate(wg.size());
                auto gU = *gpu.allocate(wu.size());
                auto gX = uploadFloats(gpu, xv);
                auto gO = *gpu.allocate(sgRows * sizeof(float));
                expect(gpu.upload(gG, std::as_bytes(std::span(wg))).has_value()
                        && gpu.upload(gU, std::as_bytes(std::span(wu))).has_value(),
                    "gpu q80 sg upload");
                expect(gpu.fusedSwiGluQ80({ gO, gG, gU, gX, sgRows, sgCols }).has_value(), "gpu fusedSwiGluQ80 ok");
                const auto co = downloadFloats(cpu, cO, sgRows);
                const auto go = downloadFloats(gpu, gO, sgRows);
                for (std::size_t r = 0; r < sgRows; ++r)
                    expect(approx(co[r], go[r], 1e-2F), "fusedSwiGluQ80 parity");
                for (auto id : { cG, cU, cX, cO })
                    (void)cpu.free(id);
                for (auto id : { gG, gU, gX, gO })
                    (void)gpu.free(id);

                // Test matVecQ80 split-K (260x2048), odd-row 2-row (513x2048), 4-row cols=512 tails (1025x512,
                // 1027x512), and 2-row (2048x256, 4096x2048)
                const std::array<std::pair<std::size_t, std::size_t>, 10> q8Shapes { { { 2048, 4096 }, { 2049, 4096 },
                    { 2048, 4064 }, { 260, 8192 }, { 260, 2048 }, { 513, 2048 }, { 1025, 512 }, { 1027, 512 },
                    { 2048, 256 }, { 4096, 2048 } } };
                for (const auto [rowsQ, colsQ] : q8Shapes) {
                    const std::size_t bprQ = colsQ / 32;
                    std::vector<std::uint8_t> wq(rowsQ * bprQ * 34ULL, 0);
                    std::vector<float> xq(colsQ);
                    for (std::size_t i = 0; i < colsQ; ++i)
                        xq[i] = 0.02F * static_cast<float>(static_cast<int>(i % 11) - 5);
                    for (std::size_t r = 0; r < rowsQ; ++r) {
                        for (std::size_t b = 0; b < bprQ; ++b) {
                            const std::size_t off = (r * bprQ + b) * 34ULL;
                            std::memcpy(wq.data() + off, &dH0, 2);
                            for (std::size_t j = 0; j < 32; ++j)
                                wq[off + 2 + j] = static_cast<std::uint8_t>(
                                    static_cast<std::int8_t>(static_cast<int>((r + b * 5 + j) % 9) - 4));
                        }
                    }
                    auto cW  = *cpu.allocate(wq.size());
                    auto cXq = uploadFloats(cpu, xq);
                    auto cOq = *cpu.allocate(rowsQ * sizeof(float));
                    expect(cpu.upload(cW, std::as_bytes(std::span(wq))).has_value(), "cpu q80 mv upload");
                    expect(cpu.matVecQ80(cOq, cW, cXq, rowsQ, colsQ).has_value(), "cpu q80 mv ok");
                    auto gW  = *gpu.allocate(wq.size());
                    auto gXq = uploadFloats(gpu, xq);
                    auto gOq = *gpu.allocate(rowsQ * sizeof(float));
                    expect(gpu.upload(gW, std::as_bytes(std::span(wq))).has_value(), "gpu q80 mv upload");
                    expect(gpu.matVecQ80(gOq, gW, gXq, rowsQ, colsQ).has_value(), "gpu q80 mv ok");
                    checkParity(downloadFloats(gpu, gOq, rowsQ), downloadFloats(cpu, cOq, rowsQ),
                        "matVecQ80 Wave1 shape parity");
                    for (auto id : { cW, cXq, cOq })
                        (void)cpu.free(id);
                    for (auto id : { gW, gXq, gOq })
                        (void)gpu.free(id);
                }

                // Test matVecF32 Wave32 override (256x2048 router and 1x2048 gate)
                const std::array<std::pair<std::size_t, std::size_t>, 2> f32Shapes { { { 256, 2048 }, { 1, 2048 } } };
                for (const auto [rowsF, colsF] : f32Shapes) {
                    std::vector<float> wf(rowsF * colsF);
                    std::vector<float> xf(colsF);
                    for (std::size_t i = 0; i < wf.size(); ++i)
                        wf[i] = 0.01F * static_cast<float>(static_cast<int>(i % 17) - 8);
                    for (std::size_t i = 0; i < xf.size(); ++i)
                        xf[i] = 0.05F * static_cast<float>(static_cast<int>(i % 7) - 3);
                    auto cWf = uploadFloats(cpu, wf);
                    auto cXf = uploadFloats(cpu, xf);
                    auto cOf = *cpu.allocate(rowsF * sizeof(float));
                    expect(cpu.matVecF32(cOf, cWf, cXf, rowsF, colsF).has_value(), "cpu f32 mv ok");
                    auto gWf = uploadFloats(gpu, wf);
                    auto gXf = uploadFloats(gpu, xf);
                    auto gOf = *gpu.allocate(rowsF * sizeof(float));
                    expect(gpu.matVecF32(gOf, gWf, gXf, rowsF, colsF).has_value(), "gpu f32 mv ok");
                    checkParity(
                        downloadFloats(gpu, gOf, rowsF), downloadFloats(cpu, cOf, rowsF), "matVecF32 Wave1 parity");
                    for (auto id : { cWf, cXf, cOf })
                        (void)cpu.free(id);
                    for (auto id : { gWf, gXf, gOf })
                        (void)gpu.free(id);
                }

                // Test non-zero gateOffset on headRmsNormSigmoidMul and alphaOffset on deltaNetPrepare
                {
                    const std::size_t nh   = 4;
                    const std::size_t hd   = 64;
                    const std::size_t gOff = 96;
                    std::vector<float> src(nh * hd);
                    std::vector<float> gateBuf(gOff + nh * hd, -9.0F);
                    std::vector<float> w(hd, 1.0F);
                    for (std::size_t i = 0; i < src.size(); ++i) {
                        src[i]            = 0.2F * static_cast<float>(static_cast<int>(i % 9) - 4);
                        gateBuf[gOff + i] = 0.15F * static_cast<float>(static_cast<int>(i % 11) - 5);
                    }
                    auto cSrc  = uploadFloats(cpu, src);
                    auto cGate = uploadFloats(cpu, gateBuf);
                    auto cW    = uploadFloats(cpu, w);
                    auto cDst  = *cpu.allocate(src.size() * sizeof(float));
                    expect(cpu.headRmsNormSigmoidMul({ cDst, cSrc, cGate, cW, nh, hd, 1e-6F, gOff }).has_value(),
                        "cpu gateOffset ok");
                    auto gSrc  = uploadFloats(gpu, src);
                    auto gGate = uploadFloats(gpu, gateBuf);
                    auto gW    = uploadFloats(gpu, w);
                    auto gDst  = *gpu.allocate(src.size() * sizeof(float));
                    expect(gpu.headRmsNormSigmoidMul({ gDst, gSrc, gGate, gW, nh, hd, 1e-6F, gOff }).has_value(),
                        "gpu gateOffset ok");
                    checkParity(downloadFloats(gpu, gDst, src.size()), downloadFloats(cpu, cDst, src.size()),
                        "headRmsNormSigmoidMul gateOffset parity");
                    for (auto id : { cSrc, cGate, cW, cDst })
                        (void)cpu.free(id);
                    for (auto id : { gSrc, gGate, gW, gDst })
                        (void)gpu.free(id);
                }
                {
                    const std::size_t nkh  = 2;
                    const std::size_t nvh  = 4;
                    const std::size_t sd   = 64;
                    const std::size_t cDim = (2 * nkh + nvh) * sd;
                    std::vector<float> cqv(cDim);
                    std::vector<float> betaAlpha(nvh * 2);
                    std::vector<float> dt(nvh);
                    std::vector<float> sa(nvh);
                    for (std::size_t i = 0; i < cDim; ++i)
                        cqv[i] = 0.1F * static_cast<float>(static_cast<int>(i % 7) - 3);
                    for (std::size_t i = 0; i < nvh; ++i) {
                        betaAlpha[i]       = -0.5F + 0.3F * static_cast<float>(i);
                        betaAlpha[nvh + i] = 0.4F - 0.2F * static_cast<float>(i);
                        dt[i]              = 0.1F * static_cast<float>(i + 1);
                        sa[i]              = -0.25F;
                    }
                    auto cQ  = *cpu.allocate(nvh * sd * sizeof(float));
                    auto cK  = *cpu.allocate(nvh * sd * sizeof(float));
                    auto cV  = *cpu.allocate(nvh * sd * sizeof(float));
                    auto cD  = *cpu.allocate(nvh * sizeof(float));
                    auto cB  = *cpu.allocate(nvh * sizeof(float));
                    auto cIn = uploadFloats(cpu, cqv);
                    auto cBA = uploadFloats(cpu, betaAlpha);
                    auto cDt = uploadFloats(cpu, dt);
                    auto cSa = uploadFloats(cpu, sa);
                    expect(
                        cpu.deltaNetPrepare({ cQ, cK, cV, cD, cB, cIn, cBA, cBA, cDt, cSa, nkh, nvh, sd, 1e-6F, nvh })
                            .has_value(),
                        "cpu alphaOffset ok");
                    auto gQ  = *gpu.allocate(nvh * sd * sizeof(float));
                    auto gK  = *gpu.allocate(nvh * sd * sizeof(float));
                    auto gV  = *gpu.allocate(nvh * sd * sizeof(float));
                    auto gD  = *gpu.allocate(nvh * sizeof(float));
                    auto gB  = *gpu.allocate(nvh * sizeof(float));
                    auto gIn = uploadFloats(gpu, cqv);
                    auto gBA = uploadFloats(gpu, betaAlpha);
                    auto gDt = uploadFloats(gpu, dt);
                    auto gSa = uploadFloats(gpu, sa);
                    expect(
                        gpu.deltaNetPrepare({ gQ, gK, gV, gD, gB, gIn, gBA, gBA, gDt, gSa, nkh, nvh, sd, 1e-6F, nvh })
                            .has_value(),
                        "gpu alphaOffset ok");
                    checkParity(downloadFloats(gpu, gD, nvh), downloadFloats(cpu, cD, nvh),
                        "deltaNetPrepare alphaOffset decay parity");
                    checkParity(downloadFloats(gpu, gB, nvh), downloadFloats(cpu, cB, nvh),
                        "deltaNetPrepare alphaOffset beta parity");
                    for (auto id : { cQ, cK, cV, cD, cB, cIn, cBA, cDt, cSa })
                        (void)cpu.free(id);
                    for (auto id : { gQ, gK, gV, gD, gB, gIn, gBA, gDt, gSa })
                        (void)gpu.free(id);
                }
            }
        }
        {
            const std::size_t hc      = 4;
            const std::size_t h       = 32;
            const std::size_t hcDim   = hc * h;
            const std::size_t batch   = 3;
            const std::size_t kern    = 3;
            const std::size_t dil     = 2;
            const std::size_t histLen = (kern - 1) * dil;
            std::vector<float> resHc(batch * hcDim);
            std::vector<float> key(batch * hcDim);
            std::vector<float> val(batch * h);
            std::vector<float> kn(hcDim);
            std::vector<float> qn(hcDim);
            std::vector<float> convIn(batch * hcDim);
            std::vector<float> ring(histLen * hcDim);
            std::vector<float> cw(hcDim * kern);
            for (std::size_t i = 0; i < resHc.size(); ++i) {
                resHc[i]  = 0.2F * static_cast<float>(static_cast<int>(i % 7) - 3);
                key[i]    = 0.3F * static_cast<float>(static_cast<int>(i % 5) - 2);
                convIn[i] = 0.15F * static_cast<float>(static_cast<int>(i % 9) - 4);
            }
            for (std::size_t i = 0; i < val.size(); ++i)
                val[i] = 0.1F * static_cast<float>(static_cast<int>(i % 11) - 5);
            for (std::size_t i = 0; i < hcDim; ++i) {
                kn[i] = 0.8F + 0.01F * static_cast<float>(i % 5);
                qn[i] = 0.7F + 0.02F * static_cast<float>(i % 3);
            }
            for (std::size_t i = 0; i < ring.size(); ++i)
                ring[i] = 0.05F * static_cast<float>(static_cast<int>(i % 7) - 3);
            for (std::size_t i = 0; i < cw.size(); ++i)
                cw[i] = 0.1F * static_cast<float>(static_cast<int>(i % 5) - 2);
            auto cRes   = uploadFloats(cpu, resHc);
            auto cKey   = uploadFloats(cpu, key);
            auto cVal   = uploadFloats(cpu, val);
            auto cKn    = uploadFloats(cpu, kn);
            auto cQn    = uploadFloats(cpu, qn);
            auto cGated = *cpu.allocate(batch * hcDim * sizeof(float));
            auto cIn    = uploadFloats(cpu, convIn);
            auto cRing  = uploadFloats(cpu, ring);
            auto cCw    = uploadFloats(cpu, cw);
            expect(cpu.pleNormGate({ cGated, cRes, cKey, cVal, cKn, cQn, hc, h, batch, 1e-6F }).has_value(),
                "cpu pleNormGate ok");
            expect(cpu.pleCircularConv1dAdd({ cRes, cGated, cIn, cRing, cCw, hcDim, histLen, 1, kern, dil, batch })
                       .has_value(),
                "cpu pleCircularConv1dAdd ok");
            auto gRes   = uploadFloats(gpu, resHc);
            auto gKey   = uploadFloats(gpu, key);
            auto gVal   = uploadFloats(gpu, val);
            auto gKn    = uploadFloats(gpu, kn);
            auto gQn    = uploadFloats(gpu, qn);
            auto gGated = *gpu.allocate(batch * hcDim * sizeof(float));
            auto gIn    = uploadFloats(gpu, convIn);
            auto gRing  = uploadFloats(gpu, ring);
            auto gCw    = uploadFloats(gpu, cw);
            expect(gpu.pleNormGate({ gGated, gRes, gKey, gVal, gKn, gQn, hc, h, batch, 1e-6F }).has_value(),
                "gpu pleNormGate ok");
            expect(gpu.pleCircularConv1dAdd({ gRes, gGated, gIn, gRing, gCw, hcDim, histLen, 1, kern, dil, batch })
                       .has_value(),
                "gpu pleCircularConv1dAdd ok");
            const auto cG  = downloadFloats(cpu, cGated, batch * hcDim);
            const auto gG  = downloadFloats(gpu, gGated, batch * hcDim);
            const auto cR  = downloadFloats(cpu, cRes, batch * hcDim);
            const auto gR  = downloadFloats(gpu, gRes, batch * hcDim);
            const auto cRg = downloadFloats(cpu, cRing, histLen * hcDim);
            const auto gRg = downloadFloats(gpu, gRing, histLen * hcDim);
            for (std::size_t i = 0; i < cG.size(); ++i)
                expect(approx(cG[i], gG[i], 1e-3F), "pleNormGate parity");
            for (std::size_t i = 0; i < cR.size(); ++i)
                expect(approx(cR[i], gR[i], 1e-3F), "pleCircularConv1dAdd res parity");
            for (std::size_t i = 0; i < cRg.size(); ++i)
                expect(approx(cRg[i], gRg[i], 1e-3F), "pleCircularConv1dAdd ring parity");
            for (auto id : { cRes, cKey, cVal, cKn, cQn, cGated, cIn, cRing, cCw })
                (void)cpu.free(id);
            for (auto id : { gRes, gKey, gVal, gKn, gQn, gGated, gIn, gRing, gCw })
                (void)gpu.free(id);
        }

        // C5. DFlash2 hcStreamMean, dflash2DynamicConv (side=0/1), and Wave32 matmat_small_f16 (batch=3).
        {
            const std::size_t hc = 4;
            const std::size_t h  = 64;
            const std::size_t b  = 3;
            std::vector<float> rh(b * hc * h);
            for (std::size_t i = 0; i < rh.size(); ++i)
                rh[i] = 0.1F * static_cast<float>(static_cast<int>(i % 13) - 6);
            auto cRh = uploadFloats(cpu, rh);
            auto cM  = *cpu.allocate(b * h * sizeof(float));
            auto gRh = uploadFloats(gpu, rh);
            auto gM  = *gpu.allocate(b * h * sizeof(float));
            expect(cpu.hcStreamMean(cM, cRh, hc, h, b).has_value() && gpu.hcStreamMean(gM, gRh, hc, h, b).has_value(),
                "hcStreamMean ok");
            const auto cm = downloadFloats(cpu, cM, b * h);
            const auto gm = downloadFloats(gpu, gM, b * h);
            for (std::size_t i = 0; i < cm.size(); ++i)
                expect(approx(cm[i], gm[i], 1e-4F), "hcStreamMean parity");
            (void)cpu.free(cRh);
            (void)cpu.free(cM);
            (void)gpu.free(gRh);
            (void)gpu.free(gM);

            const std::size_t ksz = 2;
            const std::size_t gsz = 16;
            const std::size_t ng  = h / gsz;
            std::vector<float> hin(b * h);
            std::vector<float> dyn(b * 2 * ksz * ng);
            std::vector<float> bw(2 * ksz * h);
            for (std::size_t i = 0; i < hin.size(); ++i)
                hin[i] = 0.2F * static_cast<float>(static_cast<int>(i % 9) - 4);
            for (std::size_t i = 0; i < dyn.size(); ++i)
                dyn[i] = 0.05F * static_cast<float>(static_cast<int>(i % 7) - 3);
            for (std::size_t i = 0; i < bw.size(); ++i)
                bw[i] = 0.1F * static_cast<float>(static_cast<int>(i % 5) - 2);
            auto cH = uploadFloats(cpu, hin);
            auto cD = uploadFloats(cpu, dyn);
            auto cB = uploadFloats(cpu, bw);
            auto cO = *cpu.allocate(b * h * sizeof(float));
            auto gH = uploadFloats(gpu, hin);
            auto gD = uploadFloats(gpu, dyn);
            auto gB = uploadFloats(gpu, bw);
            auto gO = *gpu.allocate(b * h * sizeof(float));
            for (std::size_t side = 0; side < 2; ++side) {
                expect(cpu.dflash2DynamicConv({ cO, cH, cD, cB, h, b, ksz, gsz, side }).has_value()
                        && gpu.dflash2DynamicConv({ gO, gH, gD, gB, h, b, ksz, gsz, side }).has_value(),
                    "dflash2DynamicConv ok");
                const auto co = downloadFloats(cpu, cO, b * h);
                const auto go = downloadFloats(gpu, gO, b * h);
                for (std::size_t i = 0; i < co.size(); ++i)
                    expect(approx(co[i], go[i], 1e-4F), "dflash2DynamicConv parity");
            }
            for (auto id : { cH, cD, cB, cO })
                (void)cpu.free(id);
            for (auto id : { gH, gD, gB, gO })
                (void)gpu.free(id);

            // Wave32 small-batch matMatF16 (batch=3).
            const std::size_t rows = 16;
            const std::size_t cols = 64;
            std::vector<float> wf(rows * cols);
            std::vector<std::uint16_t> wh(rows * cols);
            std::vector<float> x(b * cols);
            for (std::size_t i = 0; i < rows * cols; ++i) {
                wh[i] = gguf::float32ToFp16(0.05F * static_cast<float>(static_cast<int>(i % 11) - 5));
                wf[i] = gguf::fp16ToFloat32(wh[i]);
            }
            for (std::size_t i = 0; i < b * cols; ++i)
                x[i] = 0.1F * static_cast<float>(static_cast<int>(i % 7) - 3);
            auto gw = *gpu.allocate(wh.size() * sizeof(std::uint16_t));
            auto gx = uploadFloats(gpu, x);
            auto gy = *gpu.allocate(b * rows * sizeof(float));
            expect(gpu.upload(gw, std::as_bytes(std::span(wh))).has_value(), "upload small f16 W");
            expect(gpu.matMatF16({ gy, gw, gx, rows, cols, b }).has_value(), "small matMatF16 ok");
            const auto gyh = downloadFloats(gpu, gy, b * rows);
            for (std::size_t t = 0; t < b; ++t) {
                for (std::size_t r = 0; r < rows; ++r) {
                    float ref = 0.0F;
                    for (std::size_t c = 0; c < cols; ++c)
                        ref += wf[r * cols + c] * x[t * cols + c];
                    expect(approx(gyh[t * rows + r], ref, 1e-2F), "small matMatF16 parity");
                }
            }
            (void)gpu.free(gw);
            (void)gpu.free(gx);
            (void)gpu.free(gy);
        }

        // D. Tiered PinnedHostZeroCopy MoE remap parity (Q4_K: expert 0 in VRAM, expert 1 in pinned host).
        {
            const std::size_t rows     = 2;
            const std::size_t cols     = 256;
            const std::size_t expBytes = rows * 144ULL;
            std::vector<std::uint8_t> exps(2 * expBytes, 0);
            const std::uint16_t oneHalf = gguf::float32ToFp16(0.5F);
            for (std::size_t e = 0; e < 2; ++e) {
                for (std::size_t r = 0; r < rows; ++r) {
                    std::uint8_t* blk = exps.data() + e * expBytes + r * 144ULL;
                    std::memcpy(blk, &oneHalf, 2);
                    blk[4]  = 1;
                    blk[16] = static_cast<std::uint8_t>(e == 0 ? 0x11 : 0x22);
                }
            }
            std::vector<float> x(cols, 1.0F);
            const std::vector<std::uint32_t> eids { 0U, 1U };
            const std::vector<std::int32_t> remap { 0, -1 };
            auto cW = *cpu.allocate(exps.size());
            expect(cpu.upload(cW, std::as_bytes(std::span(exps))).has_value(), "cpu upload tiered ref");
            auto cX   = uploadFloats(cpu, x);
            auto cIds = *cpu.allocate(eids.size() * sizeof(std::uint32_t));
            expect(cpu.upload(cIds, std::as_bytes(std::span(eids))).has_value(), "cpu upload eids");
            auto cOut = *cpu.allocate(2 * rows * sizeof(float));
            expect(cpu.moeMatVec({ cOut, cW, gguf::TensorType::Q4_K, cX, cIds, rows, cols, 2, false }).has_value(),
                "cpu moe ref");

            auto gVram = *gpu.allocateTiered(expBytes, compute::MemoryTier::DeviceLocal, true);
            auto gHost = *gpu.allocateTiered(expBytes, compute::MemoryTier::PinnedHostZeroCopy, true);
            expect(gpu.upload(gVram, std::as_bytes(std::span(exps.data(), expBytes))).has_value()
                    && gpu.upload(gHost, std::as_bytes(std::span(exps.data() + expBytes, expBytes))).has_value(),
                "gpu upload tiered hot/cold experts");
            auto gRemap = *gpu.allocate(remap.size() * sizeof(std::int32_t));
            expect(gpu.upload(gRemap, std::as_bytes(std::span(remap))).has_value(), "gpu upload remap");
            auto gX   = uploadFloats(gpu, x);
            auto gIds = *gpu.allocate(eids.size() * sizeof(std::uint32_t));
            expect(gpu.upload(gIds, std::as_bytes(std::span(eids))).has_value(), "gpu upload eids");
            auto gOut = *gpu.allocate(2 * rows * sizeof(float));
            expect(gpu.moeMatVecTiered(
                          { gOut, gVram, gHost, gRemap, gguf::TensorType::Q4_K, gX, gIds, rows, cols, 2, false })
                       .has_value(),
                "gpu moeMatVecTiered Q4_K ok");
            const auto co = downloadFloats(cpu, cOut, 2 * rows);
            const auto go = downloadFloats(gpu, gOut, 2 * rows);
            for (std::size_t i = 0; i < 2 * rows; ++i)
                expect(approx(co[i], go[i], 1e-3F), "moeMatVecTiered Q4_K parity");
            for (auto id : { cW, cX, cIds, cOut })
                (void)cpu.free(id);
            for (auto id : { gVram, gHost, gRemap, gX, gIds, gOut })
                (void)gpu.free(id);
        }

        // Wave 2 parity tests: hcUpCombineQ80, moeTopKRouter (with ties), Q5_K/Q6_K MoE odd rows,
        // moeFusedSwiGlu, gatedDeltaNetStep (128), hcResidualInjectAndNorm (2048), headRmsNormSigmoidMul (128).
        {
            const std::size_t hc = 4;
            const std::array<std::pair<std::size_t, std::size_t>, 3> shapes { { { 2048, 256 }, { 256, 256 },
                { 256, 64 } } };
            for (const auto [hidden, loDim] : shapes) {
                const std::size_t bpr      = loDim / 32;
                const std::size_t rowBytes = bpr * 34;
                std::vector<float> resHc(hc * hidden);
                std::vector<float> loIn(loDim + hc);
                std::vector<std::uint8_t> wq(hc * hidden * rowBytes, 0);
                for (std::size_t i = 0; i < resHc.size(); ++i)
                    resHc[i] = 0.05F * static_cast<float>(static_cast<int>(i % 13) - 6);
                for (std::size_t i = 0; i < loIn.size(); ++i)
                    loIn[i] = 0.25F * static_cast<float>(static_cast<int>(i % 11) - 5);
                const std::uint16_t dH = gguf::float32ToFp16(0.02F);
                for (std::size_t r = 0; r < hc * hidden; ++r) {
                    for (std::size_t b = 0; b < bpr; ++b) {
                        const std::size_t off = r * rowBytes + b * 34;
                        std::memcpy(wq.data() + off, &dH, 2);
                        for (std::size_t j = 0; j < 32; ++j)
                            wq[off + 2 + j] = static_cast<std::uint8_t>(
                                static_cast<std::int8_t>(static_cast<int>((r + b * 3 + j) % 11) - 5));
                    }
                }
                auto cRes = uploadFloats(cpu, resHc);
                auto cLo  = uploadFloats(cpu, loIn);
                auto cW   = *cpu.allocate(wq.size());
                auto cDst = *cpu.allocate(hidden * sizeof(float));
                expect(cpu.upload(cW, std::as_bytes(std::span(wq))).has_value(), "cpu hcUpQ80 upload");
                expect(cpu.hcUpCombineQ80({ cDst, cRes, cW, cLo, hc, hidden, loDim, 1 }).has_value(),
                    "cpu hcUpCombineQ80 ok");

                auto gRes = uploadFloats(gpu, resHc);
                auto gLo  = uploadFloats(gpu, loIn);
                auto gW   = *gpu.allocate(wq.size());
                auto gDst = *gpu.allocate(hidden * sizeof(float));
                expect(gpu.upload(gW, std::as_bytes(std::span(wq))).has_value(), "gpu hcUpQ80 upload");
                expect(gpu.hcUpCombineQ80({ gDst, gRes, gW, gLo, hc, hidden, loDim, 1 }).has_value(),
                    "gpu hcUpCombineQ80 ok");

                checkParity(downloadFloats(gpu, gDst, hidden), downloadFloats(cpu, cDst, hidden),
                    "hcUpCombineQ80 dst parity", 1e-3F);
                const auto cLoOut = downloadFloats(cpu, cLo, loDim + hc);
                const auto gLoOut = downloadFloats(gpu, gLo, loDim + hc);
                for (std::size_t s = 0; s < hc; ++s)
                    expect(approx(cLoOut[loDim + s], gLoOut[loDim + s], 1e-5F), "hcUpCombineQ80 inject scalar parity");
                for (auto id : { cRes, cLo, cW, cDst })
                    (void)cpu.free(id);
                for (auto id : { gRes, gLo, gW, gDst })
                    (void)gpu.free(id);
            }
        }
        // OCL-005-03 covers a partial wave, the production shape and both rank limits.
        for (const std::size_t topK : { 1U, 8U, 16U }) {
            const std::size_t nExp  = topK == 8U ? 256U : 201U;
            const std::size_t batch = 2;
            std::vector<float> logits(batch * nExp);
            for (std::size_t t = 0; t < batch; ++t) {
                for (std::size_t e = 0; e < nExp; ++e)
                    logits[t * nExp + e] = -2.0F + 0.01F * static_cast<float>((e * 7 + t * 13) % 50);
                // Force deterministic ties across different wave lanes and register slots.
                logits[t * nExp + 17]  = 5.0F;
                logits[t * nExp + 81]  = 5.0F;
                logits[t * nExp + 200] = 5.0F;
                logits[t * nExp + 3]   = 4.5F;
                logits[t * nExp + 35]  = 4.5F;
            }
            auto cL   = uploadFloats(cpu, logits);
            auto cIds = *cpu.allocate(batch * topK * sizeof(std::uint32_t));
            auto cWs  = *cpu.allocate(batch * topK * sizeof(float));
            expect(cpu.moeTopKRouter({ cIds, cWs, cL, nExp, topK, batch }).has_value(), "cpu moeTopKRouter ok");

            auto gL   = uploadFloats(gpu, logits);
            auto gIds = *gpu.allocate(batch * topK * sizeof(std::uint32_t));
            auto gWs  = *gpu.allocate(batch * topK * sizeof(float));
            expect(gpu.moeTopKRouter({ gIds, gWs, gL, nExp, topK, batch }).has_value(), "gpu moeTopKRouter ok");

            std::vector<std::uint32_t> ci(batch * topK), gi(batch * topK);
            expect(cpu.download(cIds, std::as_writable_bytes(std::span(ci))).has_value()
                    && gpu.download(gIds, std::as_writable_bytes(std::span(gi))).has_value(),
                "moeTopKRouter id download");
            for (std::size_t i = 0; i < ci.size(); ++i)
                expect(ci[i] == gi[i], "moeTopKRouter id tie-break parity");
            checkParity(downloadFloats(gpu, gWs, batch * topK), downloadFloats(cpu, cWs, batch * topK),
                "moeTopKRouter weights parity", 1e-4F);
            for (auto id : { cL, cIds, cWs })
                (void)cpu.free(id);
            for (auto id : { gL, gIds, gWs })
                (void)gpu.free(id);
        }
        {
            const std::size_t nExp   = 4;
            const std::size_t active = 3;
            const std::size_t cols   = 512;
            const std::vector<std::uint32_t> eids { 2, 0, 3 };
            std::vector<float> xv(active * cols);
            for (std::size_t i = 0; i < xv.size(); ++i)
                xv[i] = 0.04F * static_cast<float>(static_cast<int>(i % 13) - 6);
            const std::uint16_t dH = gguf::float32ToFp16(0.125F);
            const std::array<std::size_t, 4> rowCounts { { 33, 34, 35, 64 } };
            for (const std::size_t rows : rowCounts) {
                // Q5_K small-K (4 rows/Wave32)
                {
                    const std::size_t rowBytes = (cols / 256) * 176ULL;
                    std::vector<std::uint8_t> w(nExp * rows * rowBytes, 0);
                    for (std::size_t e = 0; e < nExp; ++e) {
                        for (std::size_t r = 0; r < rows; ++r) {
                            for (std::size_t b = 0; b < cols / 256; ++b) {
                                const std::size_t off = (e * rows + r) * rowBytes + b * 176ULL;
                                std::memcpy(w.data() + off, &dH, 2);
                                // OCL-005-06 exercises every fifth bit in partial and complete waves.
                                for (std::size_t j = 0; j < 4; ++j) {
                                    w[off + 4 + j]  = 1U;
                                    w[off + 12 + j] = 1U;
                                }
                                for (std::size_t j = 0; j < 32; ++j)
                                    w[off + 16 + j]
                                        = static_cast<std::uint8_t>((j + e + r + b) % 2 == 0 ? 0xAAU : 0x55U);
                                w[off + 4] = static_cast<std::uint8_t>(1 + ((e + r) & 3));
                                w[off + 48 + ((e + r + b) & 127)]
                                    = static_cast<std::uint8_t>(0x13 + ((r * 5 + e) & 0x3F));
                            }
                        }
                    }
                    auto cW = *cpu.allocate(w.size());
                    auto cX = uploadFloats(cpu, xv);
                    auto cI = *cpu.allocate(eids.size() * sizeof(std::uint32_t));
                    auto cO = *cpu.allocate(active * rows * sizeof(float));
                    expect(cpu.upload(cW, std::as_bytes(std::span(w))).has_value()
                            && cpu.upload(cI, std::as_bytes(std::span(eids))).has_value()
                            && cpu.moeMatVec({ cO, cW, gguf::TensorType::Q5_K, cX, cI, rows, cols, active, true })
                                .has_value(),
                        "cpu moe Q5_K smallk ok");
                    auto gW = *gpu.allocate(w.size());
                    auto gX = uploadFloats(gpu, xv);
                    auto gI = *gpu.allocate(eids.size() * sizeof(std::uint32_t));
                    auto gO = *gpu.allocate(active * rows * sizeof(float));
                    expect(gpu.upload(gW, std::as_bytes(std::span(w))).has_value()
                            && gpu.upload(gI, std::as_bytes(std::span(eids))).has_value()
                            && gpu.moeMatVec({ gO, gW, gguf::TensorType::Q5_K, gX, gI, rows, cols, active, true })
                                .has_value(),
                        "gpu moe Q5_K smallk ok");
                    checkParity(downloadFloats(gpu, gO, active * rows), downloadFloats(cpu, cO, active * rows),
                        "moe Q5_K smallk 4row parity", 1e-3F);
                    for (auto id : { cW, cX, cI, cO })
                        (void)cpu.free(id);
                    for (auto id : { gW, gX, gI, gO })
                        (void)gpu.free(id);
                }
                // Q6_K (2 rows/Wave32)
                {
                    const std::size_t rowBytes = (cols / 256) * 210ULL;
                    std::vector<std::uint8_t> w(nExp * rows * rowBytes, 0);
                    for (std::size_t e = 0; e < nExp; ++e) {
                        for (std::size_t r = 0; r < rows; ++r) {
                            for (std::size_t b = 0; b < cols / 256; ++b) {
                                const std::size_t off = (e * rows + r) * rowBytes + b * 210ULL;
                                std::memcpy(w.data() + off + 208, &dH, 2);
                                w[off + 192 + (r & 15)]      = static_cast<std::uint8_t>(1 + ((e + r) & 3));
                                w[off + ((e + r + b) & 127)] = static_cast<std::uint8_t>(0x25 + ((r * 7 + e) & 0x3F));
                            }
                        }
                    }
                    auto cW = *cpu.allocate(w.size());
                    auto cX = uploadFloats(cpu, xv);
                    auto cI = *cpu.allocate(eids.size() * sizeof(std::uint32_t));
                    auto cO = *cpu.allocate(active * rows * sizeof(float));
                    expect(cpu.upload(cW, std::as_bytes(std::span(w))).has_value()
                            && cpu.upload(cI, std::as_bytes(std::span(eids))).has_value()
                            && cpu.moeMatVec({ cO, cW, gguf::TensorType::Q6_K, cX, cI, rows, cols, active, true })
                                .has_value(),
                        "cpu moe Q6_K 2row ok");
                    auto gW = *gpu.allocate(w.size());
                    auto gX = uploadFloats(gpu, xv);
                    auto gI = *gpu.allocate(eids.size() * sizeof(std::uint32_t));
                    auto gO = *gpu.allocate(active * rows * sizeof(float));
                    expect(gpu.upload(gW, std::as_bytes(std::span(w))).has_value()
                            && gpu.upload(gI, std::as_bytes(std::span(eids))).has_value()
                            && gpu.moeMatVec({ gO, gW, gguf::TensorType::Q6_K, gX, gI, rows, cols, active, true })
                                .has_value(),
                        "gpu moe Q6_K 2row ok");
                    checkParity(downloadFloats(gpu, gO, active * rows), downloadFloats(cpu, cO, active * rows),
                        "moe Q6_K 2row parity", 1e-3F);
                    for (auto id : { cW, cX, cI, cO })
                        (void)cpu.free(id);
                    for (auto id : { gW, gX, gI, gO })
                        (void)gpu.free(id);
                }
            }
        }
        {
            // Single-pass VGPR-resident gatedDeltaNetStep (32 x 128)
            const std::size_t nh = 4;
            const std::size_t hd = 128;
            std::vector<float> st(nh * hd * hd);
            std::vector<float> q(nh * hd), k(nh * hd), v(nh * hd);
            std::vector<float> dec(nh, 0.9F), bet(nh, 0.4F);
            for (std::size_t i = 0; i < st.size(); ++i)
                st[i] = 0.01F * static_cast<float>(static_cast<int>(i % 17) - 8);
            for (std::size_t i = 0; i < q.size(); ++i) {
                q[i] = 0.05F * static_cast<float>(static_cast<int>(i % 11) - 5);
                k[i] = 0.04F * static_cast<float>(static_cast<int>(i % 9) - 4);
                v[i] = 0.06F * static_cast<float>(static_cast<int>(i % 7) - 3);
            }
            auto cS = uploadFloats(cpu, st);
            auto cQ = uploadFloats(cpu, q);
            auto cK = uploadFloats(cpu, k);
            auto cV = uploadFloats(cpu, v);
            auto cD = uploadFloats(cpu, dec);
            auto cB = uploadFloats(cpu, bet);
            auto cO = *cpu.allocate(nh * hd * sizeof(float));
            expect(cpu.gatedDeltaNetStep({ cO, cS, cQ, cK, cV, cD, cB, nh, hd }).has_value(), "cpu gdn step 128 ok");
            auto gS = uploadFloats(gpu, st);
            auto gQ = uploadFloats(gpu, q);
            auto gK = uploadFloats(gpu, k);
            auto gV = uploadFloats(gpu, v);
            auto gD = uploadFloats(gpu, dec);
            auto gB = uploadFloats(gpu, bet);
            auto gO = *gpu.allocate(nh * hd * sizeof(float));
            expect(gpu.gatedDeltaNetStep({ gO, gS, gQ, gK, gV, gD, gB, nh, hd }).has_value(), "gpu gdn step 128 ok");
            checkParity(
                downloadFloats(gpu, gO, nh * hd), downloadFloats(cpu, cO, nh * hd), "gdn step 128 out parity", 1e-4F);
            checkParity(downloadFloats(gpu, gS, nh * hd * hd), downloadFloats(cpu, cS, nh * hd * hd),
                "gdn step 128 state parity", 1e-4F);
            for (auto id : { cS, cQ, cK, cV, cD, cB, cO })
                (void)cpu.free(id);
            for (auto id : { gS, gQ, gK, gV, gD, gB, gO })
                (void)gpu.free(id);
        }
        {
            // Wave32 hcResidualInjectAndNorm (4 x 2048) and headRmsNormSigmoidMul (8 x 128, non-zero gateOffset)
            const std::size_t hc     = 4;
            const std::size_t hidden = 2048;
            const std::size_t loDim  = 256;
            std::vector<float> resHc(hc * hidden), blk(hidden), lo(loDim + hc), nw(hidden, 1.0F);
            for (std::size_t i = 0; i < resHc.size(); ++i)
                resHc[i] = 0.03F * static_cast<float>(static_cast<int>(i % 19) - 9);
            for (std::size_t i = 0; i < hidden; ++i)
                blk[i] = 0.02F * static_cast<float>(static_cast<int>(i % 13) - 6);
            for (std::size_t i = 0; i < lo.size(); ++i)
                lo[i] = 0.1F * static_cast<float>(static_cast<int>(i % 7) - 3);
            auto cR  = uploadFloats(cpu, resHc);
            auto cN  = *cpu.allocate(hc * hidden * sizeof(float));
            auto cBk = uploadFloats(cpu, blk);
            auto cLo = uploadFloats(cpu, lo);
            auto cNw = uploadFloats(cpu, nw);
            expect(cpu.hcResidualInjectAndNorm({ cR, cN, cBk, cLo, cNw, loDim, hc, hidden, true, 1e-6F, hc, 1 })
                       .has_value(),
                "cpu hcInjNorm 2048 ok");
            auto gR  = uploadFloats(gpu, resHc);
            auto gN  = *gpu.allocate(hc * hidden * sizeof(float));
            auto gBk = uploadFloats(gpu, blk);
            auto gLo = uploadFloats(gpu, lo);
            auto gNw = uploadFloats(gpu, nw);
            expect(gpu.hcResidualInjectAndNorm({ gR, gN, gBk, gLo, gNw, loDim, hc, hidden, true, 1e-6F, hc, 1 })
                       .has_value(),
                "gpu hcInjNorm 2048 ok");
            checkParity(downloadFloats(gpu, gR, hc * hidden), downloadFloats(cpu, cR, hc * hidden),
                "hcInjNorm 2048 res parity", 1e-4F);
            checkParity(downloadFloats(gpu, gN, hc * hidden), downloadFloats(cpu, cN, hc * hidden),
                "hcInjNorm 2048 norm parity", 1e-4F);
            for (auto id : { cR, cN, cBk, cLo, cNw })
                (void)cpu.free(id);
            for (auto id : { gR, gN, gBk, gLo, gNw })
                (void)gpu.free(id);

            const std::size_t nh   = 8;
            const std::size_t hd   = 128;
            const std::size_t gOff = 256;
            std::vector<float> src(nh * hd), gate(gOff + nh * hd, -5.0F), w(hd, 0.9F);
            for (std::size_t i = 0; i < src.size(); ++i) {
                src[i]         = 0.08F * static_cast<float>(static_cast<int>(i % 13) - 6);
                gate[gOff + i] = 0.1F * static_cast<float>(static_cast<int>(i % 11) - 5);
            }
            auto cS = uploadFloats(cpu, src);
            auto cG = uploadFloats(cpu, gate);
            auto cW = uploadFloats(cpu, w);
            auto cO = *cpu.allocate(src.size() * sizeof(float));
            expect(cpu.headRmsNormSigmoidMul({ cO, cS, cG, cW, nh, hd, 1e-6F, gOff }).has_value(), "cpu hrmnsm 128 ok");
            auto gS = uploadFloats(gpu, src);
            auto gG = uploadFloats(gpu, gate);
            auto gW = uploadFloats(gpu, w);
            auto gO = *gpu.allocate(src.size() * sizeof(float));
            expect(gpu.headRmsNormSigmoidMul({ gO, gS, gG, gW, nh, hd, 1e-6F, gOff }).has_value(), "gpu hrmnsm 128 ok");
            checkParity(downloadFloats(gpu, gO, src.size()), downloadFloats(cpu, cO, src.size()),
                "hrmnsm 128 wave32 parity", 1e-4F);
            // OCL-005-23. The runner overwrites the recurrent result before projection.
            expect(gpu.headRmsNormSigmoidMul({ gS, gS, gG, gW, nh, hd, 1e-6F, gOff }).has_value(),
                "in-place recurrent gate");
            expect(downloadFloats(gpu, gS, src.size()) == downloadFloats(gpu, gO, src.size()), "in-place gate parity");
            for (auto id : { cS, cG, cW, cO })
                (void)cpu.free(id);
            for (auto id : { gS, gG, gW, gO })
                (void)gpu.free(id);
        }

        // Wave32 gqaAttentionBatch parity for head_dim = 128 (DFlash2 F16) and 256 kB transfer round-trip.
        {
            constexpr std::size_t dQHeads   = 16;
            constexpr std::size_t dKVHeads  = 2;
            constexpr std::size_t dHD       = 128;
            constexpr std::size_t dPosStart = 48;
            constexpr std::size_t dBatch    = 5;
            constexpr std::size_t dSeq      = dPosStart + dBatch;
            const float dScale              = 1.0F / std::sqrt(static_cast<float>(dHD));
            std::vector<float> dQ(dBatch * dQHeads * dHD);
            std::vector<float> dK(dSeq * dKVHeads * dHD);
            std::vector<float> dV(dSeq * dKVHeads * dHD);
            for (std::size_t i = 0; i < dQ.size(); ++i)
                dQ[i] = 0.04F * static_cast<float>(static_cast<int>(i % 19) - 9);
            for (std::size_t i = 0; i < dK.size(); ++i) {
                dK[i] = 0.05F * static_cast<float>(static_cast<int>(i % 17) - 8);
                dV[i] = 0.06F * static_cast<float>(static_cast<int>((i + 3) % 13) - 6);
            }
            const std::size_t rowBytes = compute::kvCacheRowBytes(compute::KvCacheType::F16, dKVHeads * dHD);
            auto cKC                   = *cpu.allocate(dSeq * rowBytes);
            auto cVC                   = *cpu.allocate(dSeq * rowBytes);
            auto gKC                   = *gpu.allocate(dSeq * rowBytes);
            auto gVC                   = *gpu.allocate(dSeq * rowBytes);
            auto cQ                    = uploadFloats(cpu, dQ);
            auto cK                    = uploadFloats(cpu, dK);
            auto cV                    = uploadFloats(cpu, dV);
            auto cO                    = *cpu.allocate(dQ.size() * sizeof(float));
            auto gQ                    = uploadFloats(gpu, dQ);
            auto gK                    = uploadFloats(gpu, dK);
            auto gV                    = uploadFloats(gpu, dV);
            auto gO                    = *gpu.allocate(dQ.size() * sizeof(float));
            expect(cpu.kvCacheAppendBatch({ cKC, cVC, cK, cV, 0, dKVHeads * dHD, dSeq, compute::KvCacheType::F16 })
                        .has_value()
                    && gpu.kvCacheAppendBatch({ gKC, gVC, gK, gV, 0, dKVHeads * dHD, dSeq, compute::KvCacheType::F16 })
                        .has_value()
                    && cpu
                        .gqaAttentionBatch({ cO, cQ, cKC, cVC, dQHeads, dKVHeads, dHD, dPosStart, dBatch, dScale,
                            compute::KvCacheType::F16 })
                        .has_value()
                    && gpu
                        .gqaAttentionBatch({ gO, gQ, gKC, gVC, dQHeads, dKVHeads, dHD, dPosStart, dBatch, dScale,
                            compute::KvCacheType::F16 })
                        .has_value(),
                "gqaAttentionBatch headDim=128 F16 ok");
            checkParity(downloadFloats(gpu, gO, dQ.size()), downloadFloats(cpu, cO, dQ.size()),
                "gqaAttentionBatch headDim=128 F16 wave32 parity", 5e-3F);
            for (auto id : { cKC, cVC, cQ, cK, cV, cO })
                (void)cpu.free(id);
            for (auto id : { gKC, gVC, gQ, gK, gV, gO })
                (void)gpu.free(id);

            constexpr std::size_t dmaBytes = 256ULL * 1024ULL;
            std::vector<std::byte> dmaSrc(dmaBytes);
            std::vector<std::byte> dmaDst(dmaBytes, std::byte { 0 });
            for (std::size_t i = 0; i < dmaBytes; ++i)
                dmaSrc[i] = static_cast<std::byte>((i * 53U + 7U) & 0xFFU);
            auto dmaBuf = *gpu.allocate(dmaBytes);
            expect(gpu.upload(dmaBuf, dmaSrc).has_value() && gpu.download(dmaBuf, dmaDst).has_value(),
                "256 kB direct transfer upload/download ok");
            expect(dmaDst == dmaSrc, "256 kB direct transfer byte-for-byte parity");
            (void)gpu.free(dmaBuf);
        }

        // Lever 1/2/3 parity: uploadAsync, strided DeltaNet/conv/headNorm, qSplitNormRope, dense IQ4_XS, sub-4-bit IQ*.
        {
            // 1. uploadAsync round-trip.
            std::vector<float> uaSrc(512);
            for (std::size_t i = 0; i < uaSrc.size(); ++i)
                uaSrc[i] = 0.25F * static_cast<float>(i) - 3.0F;
            auto uaBuf = *gpu.allocate(uaSrc.size() * sizeof(float));
            expect(gpu.uploadAsync(uaBuf, std::as_bytes(std::span(uaSrc))).has_value(), "uploadAsync ok");
            expect(gpu.flush().has_value(), "uploadAsync flush ok");
            checkParity(downloadFloats(gpu, uaBuf, uaSrc.size()), uaSrc, "uploadAsync parity");
            (void)gpu.free(uaBuf);

            // 2. Strided causalConv1dSiluBatch & causalConv1dSiluBatchSnap.
            constexpr std::size_t sBatch = 3;
            constexpr std::size_t sConv  = 16;
            constexpr std::size_t sKS    = 4;
            constexpr std::size_t sOff   = 8;
            constexpr std::size_t sStr   = 32;
            std::vector<float> sIn(sBatch * sStr, 0.0F);
            std::vector<float> sWt(sConv * sKS);
            std::vector<float> sSt(sConv * (sKS - 1));
            for (std::size_t i = 0; i < sIn.size(); ++i)
                sIn[i] = 0.3F * std::sin(static_cast<float>(i) * 0.17F);
            for (std::size_t i = 0; i < sWt.size(); ++i)
                sWt[i] = 0.2F * std::cos(static_cast<float>(i) * 0.13F);
            for (std::size_t i = 0; i < sSt.size(); ++i)
                sSt[i] = 0.1F * std::sin(static_cast<float>(i) * 0.21F);
            auto cSIn = uploadFloats(cpu, sIn), cSWt = uploadFloats(cpu, sWt), cSSt = uploadFloats(cpu, sSt);
            auto gSIn = uploadFloats(gpu, sIn), gSWt = uploadFloats(gpu, sWt), gSSt = uploadFloats(gpu, sSt);
            auto cSOut = *cpu.allocate(sBatch * sConv * sizeof(float));
            auto gSOut = *gpu.allocate(sBatch * sConv * sizeof(float));
            expect(cpu.causalConv1dSiluBatch({ cSOut, cSSt, cSIn, cSWt, sConv, sKS, sBatch, sStr, sOff }).has_value()
                    && gpu.causalConv1dSiluBatch({ gSOut, gSSt, gSIn, gSWt, sConv, sKS, sBatch, sStr, sOff })
                        .has_value(),
                "strided causalConv1dSiluBatch ok");
            checkParity(downloadFloats(gpu, gSOut, sBatch * sConv), downloadFloats(cpu, cSOut, sBatch * sConv),
                "strided causalConv1dSiluBatch parity");
            expect(cpu.upload(cSSt, std::as_bytes(std::span(sSt))).has_value()
                    && gpu.upload(gSSt, std::as_bytes(std::span(sSt))).has_value(),
                "reset conv state ok");
            std::vector<compute::BufferId> cSnaps, gSnaps;
            for (std::size_t i = 0; i < sBatch - 1; ++i) {
                cSnaps.push_back(*cpu.allocate(sSt.size() * sizeof(float)));
                gSnaps.push_back(*gpu.allocate(sSt.size() * sizeof(float)));
            }
            expect(cpu.causalConv1dSiluBatchSnap({ cSOut, cSSt, cSIn, cSWt, cSnaps, sConv, sKS, sBatch, sStr, sOff })
                        .has_value()
                    && gpu
                        .causalConv1dSiluBatchSnap({ gSOut, gSSt, gSIn, gSWt, gSnaps, sConv, sKS, sBatch, sStr, sOff })
                        .has_value(),
                "strided causalConv1dSiluBatchSnap ok");
            checkParity(downloadFloats(gpu, gSOut, sBatch * sConv), downloadFloats(cpu, cSOut, sBatch * sConv),
                "strided causalConv1dSiluBatchSnap out parity");
            checkParity(downloadFloats(gpu, gSnaps[0], sSt.size()), downloadFloats(cpu, cSnaps[0], sSt.size()),
                "strided causalConv1dSiluBatchSnap snap0 parity");
            for (auto id : cSnaps)
                (void)cpu.free(id);
            for (auto id : gSnaps)
                (void)gpu.free(id);
            for (auto id : { cSIn, cSWt, cSSt, cSOut })
                (void)cpu.free(id);
            for (auto id : { gSIn, gSWt, gSSt, gSOut })
                (void)gpu.free(id);

            // 3. Strided deltaNetPrepareBatch.
            constexpr std::size_t dpK  = 2;
            constexpr std::size_t dpV  = 4;
            constexpr std::size_t dpS  = 64;
            constexpr std::size_t dpB  = 3;
            constexpr std::size_t baSt = 16;
            std::vector<float> dpQkv(dpB * (2 * dpK + dpV) * dpS), dpBA(dpB * baSt);
            std::vector<float> dpDt(dpV, 0.1F), dpA(dpV, -0.5F);
            for (std::size_t i = 0; i < dpQkv.size(); ++i)
                dpQkv[i] = 0.2F * std::sin(static_cast<float>(i) * 0.11F);
            for (std::size_t i = 0; i < dpBA.size(); ++i)
                dpBA[i] = 0.3F * std::cos(static_cast<float>(i) * 0.19F);
            auto cDq = *cpu.allocate(dpB * dpV * dpS * sizeof(float)),
                 cDk = *cpu.allocate(dpB * dpV * dpS * sizeof(float)),
                 cDv = *cpu.allocate(dpB * dpV * dpS * sizeof(float)), cDd = *cpu.allocate(dpB * dpV * sizeof(float)),
                 cDb  = *cpu.allocate(dpB * dpV * sizeof(float));
            auto cQkv = uploadFloats(cpu, dpQkv), cBA = uploadFloats(cpu, dpBA), cDt = uploadFloats(cpu, dpDt),
                 cSA = uploadFloats(cpu, dpA);
            auto gDq = *gpu.allocate(dpB * dpV * dpS * sizeof(float)),
                 gDk = *gpu.allocate(dpB * dpV * dpS * sizeof(float)),
                 gDv = *gpu.allocate(dpB * dpV * dpS * sizeof(float)), gDd = *gpu.allocate(dpB * dpV * sizeof(float)),
                 gDb  = *gpu.allocate(dpB * dpV * sizeof(float));
            auto gQkv = uploadFloats(gpu, dpQkv), gBA = uploadFloats(gpu, dpBA), gDt = uploadFloats(gpu, dpDt),
                 gSA = uploadFloats(gpu, dpA);
            expect(cpu.deltaNetPrepareBatch(
                          { cDq, cDk, cDv, cDd, cDb, cQkv, cBA, cBA, cDt, cSA, dpK, dpV, dpS, 1e-6F, dpB, baSt, 4, 0 })
                        .has_value()
                    && gpu
                        .deltaNetPrepareBatch({ gDq, gDk, gDv, gDd, gDb, gQkv, gBA, gBA, gDt, gSA, dpK, dpV, dpS, 1e-6F,
                            dpB, baSt, 4, 0 })
                        .has_value(),
                "strided deltaNetPrepareBatch ok");
            checkParity(downloadFloats(gpu, gDd, dpB * dpV), downloadFloats(cpu, cDd, dpB * dpV),
                "strided deltaNetPrepareBatch decay parity");
            checkParity(downloadFloats(gpu, gDb, dpB * dpV), downloadFloats(cpu, cDb, dpB * dpV),
                "strided deltaNetPrepareBatch beta parity");
            for (auto id : { cDq, cDk, cDv, cDd, cDb, cQkv, cBA, cDt, cSA })
                (void)cpu.free(id);
            for (auto id : { gDq, gDk, gDv, gDd, gDb, gQkv, gBA, gDt, gSA })
                (void)gpu.free(id);

            // 4. Strided headRmsNormSigmoidMul.
            constexpr std::size_t hnH = 4, hnD = 64, hnB = 3, hnSt = 4 * 64 + 64;
            std::vector<float> hnSrc(hnB * hnH * hnD), hnGate(hnB * hnSt), hnW(hnD, 0.9F);
            for (std::size_t i = 0; i < hnSrc.size(); ++i)
                hnSrc[i] = 0.3F * std::sin(static_cast<float>(i) * 0.09F);
            for (std::size_t i = 0; i < hnGate.size(); ++i)
                hnGate[i] = 0.5F * std::cos(static_cast<float>(i) * 0.07F);
            auto cHnS = uploadFloats(cpu, hnSrc), cHnG = uploadFloats(cpu, hnGate), cHnW = uploadFloats(cpu, hnW),
                 cHnO = *cpu.allocate(hnSrc.size() * sizeof(float));
            auto gHnS = uploadFloats(gpu, hnSrc), gHnG = uploadFloats(gpu, hnGate), gHnW = uploadFloats(gpu, hnW),
                 gHnO = *gpu.allocate(hnSrc.size() * sizeof(float));
            expect(
                cpu.headRmsNormSigmoidMul({ cHnO, cHnS, cHnG, cHnW, hnB * hnH, hnD, 1e-6F, 32, hnSt, hnH }).has_value()
                    && gpu.headRmsNormSigmoidMul({ gHnO, gHnS, gHnG, gHnW, hnB * hnH, hnD, 1e-6F, 32, hnSt, hnH })
                        .has_value(),
                "strided headRmsNormSigmoidMul ok");
            checkParity(downloadFloats(gpu, gHnO, hnSrc.size()), downloadFloats(cpu, cHnO, hnSrc.size()),
                "strided headRmsNormSigmoidMul parity");
            for (auto id : { cHnS, cHnG, cHnW, cHnO })
                (void)cpu.free(id);
            for (auto id : { gHnS, gHnG, gHnW, gHnO })
                (void)gpu.free(id);

            // 5. Fused qSplitNormRope.
            constexpr std::size_t qrH = 4, qrD = 128, qrB = 3, qrRope = 64;
            std::vector<float> qrFull(qrB * qrH * 2 * qrD), qrW(qrD, 1.1F);
            for (std::size_t i = 0; i < qrFull.size(); ++i)
                qrFull[i] = 0.25F * std::sin(static_cast<float>(i) * 0.13F);
            auto cQrF = uploadFloats(cpu, qrFull), cQrW = uploadFloats(cpu, qrW);
            auto cQrO = *cpu.allocate(qrB * qrH * qrD * sizeof(float));
            auto cQrG = *cpu.allocate(qrB * qrH * qrD * sizeof(float));
            auto gQrF = uploadFloats(gpu, qrFull), gQrW = uploadFloats(gpu, qrW);
            auto gQrO = *gpu.allocate(qrB * qrH * qrD * sizeof(float));
            auto gQrG = *gpu.allocate(qrB * qrH * qrD * sizeof(float));
            expect(cpu.qSplitNormRope({ cQrO, cQrG, cQrF, cQrW, qrH, qrD, 7, 10000.0F, qrRope, qrB, 1e-6F }).has_value()
                    && gpu.qSplitNormRope({ gQrO, gQrG, gQrF, gQrW, qrH, qrD, 7, 10000.0F, qrRope, qrB, 1e-6F })
                        .has_value(),
                "qSplitNormRope ok");
            checkParity(downloadFloats(gpu, gQrO, qrB * qrH * qrD), downloadFloats(cpu, cQrO, qrB * qrH * qrD),
                "qSplitNormRope qOut parity", 1e-4F);
            checkParity(downloadFloats(gpu, gQrG, qrB * qrH * qrD), downloadFloats(cpu, cQrG, qrB * qrH * qrD),
                "qSplitNormRope gateOut parity");
            for (auto id : { cQrF, cQrW, cQrO, cQrG })
                (void)cpu.free(id);
            for (auto id : { gQrF, gQrW, gQrO, gQrG })
                (void)gpu.free(id);

            // 6. Dense IQ4_XS (matVec, batch=3 small, batch=32 WMMA).
            constexpr std::size_t iqR = 64, iqC = 256, iqB3 = 3, iqB32 = 32;
            std::vector<gguf::BlockIQ4XS> wIq4(iqR * (iqC / 256));
            for (std::size_t i = 0; i < wIq4.size(); ++i) {
                wIq4[i].d       = 0x1C00U; // 1/1024 realistic GGUF scale.
                wIq4[i].scalesH = static_cast<std::uint16_t>((i * 23U) & 0xFFFFU);
                for (std::size_t s = 0; s < 4; ++s)
                    wIq4[i].scalesL[s] = static_cast<std::uint8_t>((i * 11U + s * 37U) & 0xFFU);
                for (std::size_t q = 0; q < 128; ++q)
                    wIq4[i].qs[q] = static_cast<std::uint8_t>((i * 17U + q * 29U) & 0xFFU);
            }
            std::vector<float> iqX(iqB32 * iqC);
            for (std::size_t i = 0; i < iqX.size(); ++i)
                iqX[i] = 0.2F * std::cos(static_cast<float>(i) * 0.031F);
            auto cWIq4 = *cpu.allocate(wIq4.size() * sizeof(gguf::BlockIQ4XS));
            auto gWIq4 = *gpu.allocate(wIq4.size() * sizeof(gguf::BlockIQ4XS));
            expect(cpu.upload(cWIq4, std::as_bytes(std::span(wIq4))).has_value()
                    && gpu.upload(gWIq4, std::as_bytes(std::span(wIq4))).has_value(),
                "upload IQ4_XS weights ok");
            auto cIqX = uploadFloats(cpu, iqX), gIqX = uploadFloats(gpu, iqX);
            auto cIqO = *cpu.allocate(iqB32 * iqR * sizeof(float)), gIqO = *gpu.allocate(iqB32 * iqR * sizeof(float));
            expect(cpu.matVecIQ4XS(cIqO, cWIq4, cIqX, iqR, iqC).has_value()
                    && gpu.matVecIQ4XS(gIqO, gWIq4, gIqX, iqR, iqC).has_value(),
                "matVecIQ4XS ok");
            checkParity(downloadFloats(gpu, gIqO, iqR), downloadFloats(cpu, cIqO, iqR), "matVecIQ4XS parity", 5e-3F);
            expect(cpu.matMatIQ4XS({ cIqO, cWIq4, cIqX, iqR, iqC, iqB3 }).has_value()
                    && gpu.matMatIQ4XS({ gIqO, gWIq4, gIqX, iqR, iqC, iqB3 }).has_value(),
                "matMatIQ4XS batch=3 ok");
            checkParity(downloadFloats(gpu, gIqO, iqB3 * iqR), downloadFloats(cpu, cIqO, iqB3 * iqR),
                "matMatIQ4XS batch=3 parity", 5e-3F);
            expect(cpu.matMatIQ4XS({ cIqO, cWIq4, cIqX, iqR, iqC, iqB32 }).has_value()
                    && gpu.matMatIQ4XS({ gIqO, gWIq4, gIqX, iqR, iqC, iqB32 }).has_value(),
                "matMatIQ4XS batch=32 ok");
            const auto iq32Got = downloadFloats(gpu, gIqO, iqB32 * iqR);
            const auto iq32Ref = downloadFloats(cpu, cIqO, iqB32 * iqR);
            float iq32MaxRef   = 1.0F;
            float iq32MaxDiff  = 0.0F;
            std::size_t maxIdx = 0;
            for (std::size_t i = 0; i < iq32Ref.size(); ++i) {
                iq32MaxRef    = std::max(iq32MaxRef, std::abs(iq32Ref[i]));
                const float d = std::abs(iq32Got[i] - iq32Ref[i]);
                if (d > iq32MaxDiff) {
                    iq32MaxDiff = d;
                    maxIdx      = i;
                }
            }
            const float iq32Tol = std::max(1e-3F, 1e-3F * iq32MaxRef);
            if (iq32MaxDiff > iq32Tol) {
                std::cerr << "matMatIQ4XS batch=32 maxDiff=" << iq32MaxDiff << " tol=" << iq32Tol
                          << " maxRef=" << iq32MaxRef << " idx=" << maxIdx << " got=" << iq32Got[maxIdx]
                          << " ref=" << iq32Ref[maxIdx] << '\n';
            }
            checkParity(iq32Got, iq32Ref, "matMatIQ4XS batch=32 parity", iq32Tol);
            for (auto id : { cWIq4, cIqX, cIqO })
                (void)cpu.free(id);
            for (auto id : { gWIq4, gIqX, gIqO })
                (void)gpu.free(id);

            // 7. All 6 sub-4-bit IQ* MoE types (moeMatVec, moeFusedSwiGlu, moeGroupedFusedSwiGlu, moeGroupedMatMul).
            const std::array<std::pair<gguf::TensorType, std::size_t>, 6> sub4Types { {
                { gguf::TensorType::IQ2_XXS, gguf::iq2XxsBlockBytes },
                { gguf::TensorType::IQ2_XS, gguf::iq2XsBlockBytes },
                { gguf::TensorType::IQ3_XXS, gguf::iq3XxsBlockBytes },
                { gguf::TensorType::IQ3_S, gguf::iq3SBlockBytes },
                { gguf::TensorType::IQ2_S, gguf::iq2SBlockBytes },
                { gguf::TensorType::IQ1_M, gguf::iq1MBlockBytes },
            } };
            constexpr std::size_t mExp = 4, mR = 8, mC = 256, mTopK = 2, mTok = 3, mAct = mTok * mTopK;
            std::vector<float> mX(mTok * mC);
            for (std::size_t i = 0; i < mX.size(); ++i)
                mX[i] = 0.25F * std::sin(static_cast<float>(i) * 0.05F);
            const std::vector<std::uint32_t> mIds { 0, 2, 2, 1, 0, 2 };
            auto cmX = uploadFloats(cpu, mX), gmX = uploadFloats(gpu, mX);
            auto cmIds = *cpu.allocate(mAct * sizeof(std::uint32_t));
            auto gmIds = *gpu.allocate(mAct * sizeof(std::uint32_t));
            expect(cpu.upload(cmIds, std::as_bytes(std::span(mIds))).has_value()
                    && gpu.upload(gmIds, std::as_bytes(std::span(mIds))).has_value(),
                "upload sub4 expertIds ok");
            auto cmOff = *cpu.allocate((mExp + 1) * sizeof(std::uint32_t));
            auto gmOff = *gpu.allocate((mExp + 1) * sizeof(std::uint32_t));
            auto cmSl  = *cpu.allocate(mAct * sizeof(std::uint32_t));
            auto gmSl  = *gpu.allocate(mAct * sizeof(std::uint32_t));
            expect(cpu.moeBuildExpertSchedule(cmOff, cmSl, cmIds, mAct, mExp).has_value()
                    && gpu.moeBuildExpertSchedule(gmOff, gmSl, gmIds, mAct, mExp).has_value(),
                "build sub4 CSR schedule ok");
            auto cmO = *cpu.allocate(mAct * mR * sizeof(float)), gmO = *gpu.allocate(mAct * mR * sizeof(float));
            for (const auto& [qt, blkB] : sub4Types) {
                std::vector<std::byte> gBytes(mExp * mR * blkB), uBytes(mExp * mR * blkB);
                for (std::size_t row = 0; row < mExp * mR; ++row) {
                    auto* gp = reinterpret_cast<std::uint8_t*>(gBytes.data() + row * blkB);
                    auto* up = reinterpret_cast<std::uint8_t*>(uBytes.data() + row * blkB);
                    for (std::size_t j = 0; j < blkB; ++j) {
                        gp[j] = static_cast<std::uint8_t>((row * 31U + j * 13U + 5U) & 0xFFU);
                        up[j] = static_cast<std::uint8_t>((row * 19U + j * 29U + 11U) & 0xFFU);
                    }
                    if (qt == gguf::TensorType::IQ1_M) {
                        // Set valid FP16 super-scale nibbles (0x2C00 = 0.0625) in scales[0..3] top nibbles.
                        gp[49] = static_cast<std::uint8_t>(gp[49] & 0x0FU);
                        gp[51] = static_cast<std::uint8_t>((gp[51] & 0x0FU) | 0xC0U);
                        gp[53] = static_cast<std::uint8_t>((gp[53] & 0x0FU) | 0x20U);
                        gp[55] = static_cast<std::uint8_t>(gp[55] & 0x0FU);
                        up[49] = static_cast<std::uint8_t>(up[49] & 0x0FU);
                        up[51] = static_cast<std::uint8_t>((up[51] & 0x0FU) | 0xC0U);
                        up[53] = static_cast<std::uint8_t>((up[53] & 0x0FU) | 0x20U);
                        up[55] = static_cast<std::uint8_t>(up[55] & 0x0FU);
                    } else {
                        gp[0] = 0x00U;
                        gp[1] = 0x30U; // 0.125 FP16
                        up[0] = 0x00U;
                        up[1] = 0x2CU; // 0.0625 FP16
                    }
                }
                auto cg = *cpu.allocate(gBytes.size()), cu = *cpu.allocate(uBytes.size());
                auto gg = *gpu.allocate(gBytes.size()), gu = *gpu.allocate(uBytes.size());
                expect(cpu.upload(cg, gBytes).has_value() && cpu.upload(cu, uBytes).has_value()
                        && gpu.upload(gg, gBytes).has_value() && gpu.upload(gu, uBytes).has_value(),
                    "upload sub4 weights ok");
                expect(cpu.moeMatVec({ cmO, cg, qt, cmX, cmIds, mR, mC, mAct, false, mTopK }).has_value()
                        && gpu.moeMatVec({ gmO, gg, qt, gmX, gmIds, mR, mC, mAct, false, mTopK }).has_value(),
                    "sub4 moeMatVec ok");
                checkParity(downloadFloats(gpu, gmO, mAct * mR), downloadFloats(cpu, cmO, mAct * mR),
                    "sub4 moeMatVec parity", 1e-3F);
                expect(cpu.moeFusedSwiGlu({ cmO, cg, cu, qt, cmX, cmIds, mR, mC, mAct, mTopK }).has_value()
                        && gpu.moeFusedSwiGlu({ gmO, gg, gu, qt, gmX, gmIds, mR, mC, mAct, mTopK }).has_value(),
                    "sub4 moeFusedSwiGlu ok");
                // Synthetic IQ3_S rows reach |ref| > 1600 (1 FP32 ULP ~= 1.2e-4), so allow 2e-3 absolute (rel < 1e-6).
                checkParity(downloadFloats(gpu, gmO, mAct * mR), downloadFloats(cpu, cmO, mAct * mR),
                    "sub4 moeFusedSwiGlu parity", 2e-3F);
                expect(
                    cpu.moeGroupedFusedSwiGlu({ cmO, cg, cu, qt, cmX, cmIds, cmOff, cmSl, mR, mC, mExp, mAct, mTopK })
                            .has_value()
                        && gpu
                            .moeGroupedFusedSwiGlu(
                                { gmO, gg, gu, qt, gmX, gmIds, gmOff, gmSl, mR, mC, mExp, mAct, mTopK })
                            .has_value(),
                    "sub4 moeGroupedFusedSwiGlu ok");
                checkParity(downloadFloats(gpu, gmO, mAct * mR), downloadFloats(cpu, cmO, mAct * mR),
                    "sub4 moeGroupedFusedSwiGlu parity", 1e-3F);
                expect(cpu.moeGroupedMatMul({ cmO, cg, qt, cmX, cmIds, cmOff, cmSl, mR, mC, mExp, mAct, mTopK })
                            .has_value()
                        && gpu.moeGroupedMatMul({ gmO, gg, qt, gmX, gmIds, gmOff, gmSl, mR, mC, mExp, mAct, mTopK })
                            .has_value(),
                    "sub4 moeGroupedMatMul ok");
                checkParity(downloadFloats(gpu, gmO, mAct * mR), downloadFloats(cpu, cmO, mAct * mR),
                    "sub4 moeGroupedMatMul parity", 1e-3F);
                (void)cpu.free(cg);
                (void)cpu.free(cu);
                (void)gpu.free(gg);
                (void)gpu.free(gu);
            }
            for (auto id : { cmX, cmIds, cmOff, cmSl, cmO })
                (void)cpu.free(id);
            for (auto id : { gmX, gmIds, gmOff, gmSl, gmO })
                (void)gpu.free(id);

            // 8. Non-causal gqaAttentionBatch (causal = false) parity for DFlash2 (headDim=128 F16, headDim=256 Q4_0).
            struct NonCausalCase {
                std::size_t headDim;
                compute::KvCacheType kvType;
                std::size_t posStart;
                float tol;
            };
            const std::array<NonCausalCase, 2> ncCases { {
                { 128U, compute::KvCacheType::F16, 5U, 2.5e-3F },
                { 256U, compute::KvCacheType::Q4_0, 6U, 1.5e-2F },
            } };
            for (const auto& tc : ncCases) {
                constexpr std::size_t ncQH = 8, ncKVH = 2, ncBatch = 4;
                const std::size_t ncSeq   = tc.posStart + ncBatch;
                const std::size_t ncKvDim = ncKVH * tc.headDim;
                const float ncScale       = 1.0F / std::sqrt(static_cast<float>(tc.headDim));
                std::vector<float> ncK(ncSeq * ncKvDim), ncV(ncSeq * ncKvDim), ncQ(ncBatch * ncQH * tc.headDim);
                for (std::size_t i = 0; i < ncK.size(); ++i) {
                    ncK[i] = 0.35F * std::sin(static_cast<float>(i) * 0.031F + 0.1F);
                    ncV[i] = 0.35F * std::cos(static_cast<float>(i) * 0.029F - 0.2F);
                }
                for (std::size_t i = 0; i < ncQ.size(); ++i)
                    ncQ[i] = 0.35F * std::sin(static_cast<float>(i) * 0.023F + 0.4F);
                auto cK = uploadFloats(cpu, ncK), cV = uploadFloats(cpu, ncV), cQ = uploadFloats(cpu, ncQ);
                auto gK = uploadFloats(gpu, ncK), gV = uploadFloats(gpu, ncV), gQ = uploadFloats(gpu, ncQ);
                const std::size_t rb = compute::kvCacheRowBytes(tc.kvType, ncKvDim);
                auto cKc = *cpu.allocate(ncSeq * rb), cVc = *cpu.allocate(ncSeq * rb);
                auto gKc = *gpu.allocate(ncSeq * rb), gVc = *gpu.allocate(ncSeq * rb);
                auto cO = *cpu.allocate(ncQ.size() * sizeof(float)), gO = *gpu.allocate(ncQ.size() * sizeof(float));
                expect(cpu.kvCacheAppendBatch({ cKc, cVc, cK, cV, 0, ncKvDim, ncSeq, tc.kvType }).has_value()
                        && gpu.kvCacheAppendBatch({ gKc, gVc, gK, gV, 0, ncKvDim, ncSeq, tc.kvType }).has_value(),
                    "non-causal gqa kv append ok");
                expect(cpu.gqaAttentionBatch({ cO, cQ, cKc, cVc, ncQH, ncKVH, tc.headDim, tc.posStart, ncBatch, ncScale,
                                                 tc.kvType, false })
                            .has_value()
                        && gpu
                            .gqaAttentionBatch({ gO, gQ, gKc, gVc, ncQH, ncKVH, tc.headDim, tc.posStart, ncBatch,
                                ncScale, tc.kvType, false })
                            .has_value(),
                    "non-causal gqaAttentionBatch ok");
                checkParity(downloadFloats(gpu, gO, ncQ.size()), downloadFloats(cpu, cO, ncQ.size()),
                    "non-causal gqaAttentionBatch parity", tc.tol);
                for (auto id : { cK, cV, cQ, cKc, cVc, cO })
                    (void)cpu.free(id);
                for (auto id : { gK, gV, gQ, gKc, gVc, gO })
                    (void)gpu.free(id);
            }

            // 9. Sub-4-bit IQ3_XXS / IQ2_XXS WMMA grouped MoE parity (batch=32, topK=2 => activeCount=64 >= 64).
            const std::array<std::pair<gguf::TensorType, std::size_t>, 2> wmmaSub4Types { {
                { gguf::TensorType::IQ3_XXS, gguf::iq3XxsBlockBytes },
                { gguf::TensorType::IQ2_XXS, gguf::iq2XxsBlockBytes },
            } };
            constexpr std::size_t wExp = 4, wR = 64, wC = 256, wTopK = 2, wTok = 32, wAct = wTok * wTopK;
            std::vector<float> wX(wTok * wC);
            for (std::size_t i = 0; i < wX.size(); ++i)
                wX[i] = 0.25F * std::sin(static_cast<float>(i) * 0.037F);
            std::vector<std::uint32_t> wIds(wAct);
            for (std::size_t i = 0; i < wAct; ++i)
                wIds[i] = static_cast<std::uint32_t>((i + (i / wTopK)) % wExp);
            auto cwX = uploadFloats(cpu, wX), gwX = uploadFloats(gpu, wX);
            auto cwIds = *cpu.allocate(wAct * sizeof(std::uint32_t));
            auto gwIds = *gpu.allocate(wAct * sizeof(std::uint32_t));
            expect(cpu.upload(cwIds, std::as_bytes(std::span(wIds))).has_value()
                    && gpu.upload(gwIds, std::as_bytes(std::span(wIds))).has_value(),
                "upload sub4 wmma expertIds ok");
            auto cwOff = *cpu.allocate((wExp + 1) * sizeof(std::uint32_t));
            auto gwOff = *gpu.allocate((wExp + 1) * sizeof(std::uint32_t));
            auto cwSl  = *cpu.allocate(wAct * sizeof(std::uint32_t));
            auto gwSl  = *gpu.allocate(wAct * sizeof(std::uint32_t));
            expect(cpu.moeBuildExpertSchedule(cwOff, cwSl, cwIds, wAct, wExp).has_value()
                    && gpu.moeBuildExpertSchedule(gwOff, gwSl, gwIds, wAct, wExp).has_value(),
                "build sub4 wmma CSR schedule ok");
            auto cwO = *cpu.allocate(wAct * wR * sizeof(float)), gwO = *gpu.allocate(wAct * wR * sizeof(float));
            for (const auto& [qt, blkB] : wmmaSub4Types) {
                std::vector<std::byte> gBytes(wExp * wR * blkB), uBytes(wExp * wR * blkB);
                for (std::size_t row = 0; row < wExp * wR; ++row) {
                    auto* gp = reinterpret_cast<std::uint8_t*>(gBytes.data() + row * blkB);
                    auto* up = reinterpret_cast<std::uint8_t*>(uBytes.data() + row * blkB);
                    for (std::size_t j = 0; j < blkB; ++j) {
                        gp[j] = static_cast<std::uint8_t>((row * 37U + j * 17U + 7U) & 0xFFU);
                        up[j] = static_cast<std::uint8_t>((row * 23U + j * 31U + 13U) & 0xFFU);
                    }
                    gp[0] = 0x00U;
                    gp[1] = 0x30U; // 0.125 FP16
                    up[0] = 0x00U;
                    up[1] = 0x2CU; // 0.0625 FP16
                }
                auto cg = *cpu.allocate(gBytes.size()), cu = *cpu.allocate(uBytes.size());
                auto gg = *gpu.allocate(gBytes.size()), gu = *gpu.allocate(uBytes.size());
                expect(cpu.upload(cg, gBytes).has_value() && cpu.upload(cu, uBytes).has_value()
                        && gpu.upload(gg, gBytes).has_value() && gpu.upload(gu, uBytes).has_value(),
                    "upload sub4 wmma weights ok");
                expect(
                    cpu.moeGroupedFusedSwiGlu({ cwO, cg, cu, qt, cwX, cwIds, cwOff, cwSl, wR, wC, wExp, wAct, wTopK })
                            .has_value()
                        && gpu
                            .moeGroupedFusedSwiGlu(
                                { gwO, gg, gu, qt, gwX, gwIds, gwOff, gwSl, wR, wC, wExp, wAct, wTopK })
                            .has_value(),
                    "sub4 wmma moeGroupedFusedSwiGlu ok");
                const std::vector<float> swRef = downloadFloats(cpu, cwO, wAct * wR);
                const std::vector<float> swGot = downloadFloats(gpu, gwO, wAct * wR);
                float swMaxRef                 = 1.0F;
                for (float v : swRef)
                    swMaxRef = std::max(swMaxRef, std::abs(v));
                checkParity(swGot, swRef, "sub4 wmma moeGroupedFusedSwiGlu parity", std::max(2e-2F, 5e-3F * swMaxRef));
                expect(cpu.moeGroupedMatMul({ cwO, cg, qt, cwX, cwIds, cwOff, cwSl, wR, wC, wExp, wAct, wTopK })
                            .has_value()
                        && gpu.moeGroupedMatMul({ gwO, gg, qt, gwX, gwIds, gwOff, gwSl, wR, wC, wExp, wAct, wTopK })
                            .has_value(),
                    "sub4 wmma moeGroupedMatMul ok");
                const std::vector<float> mmRef = downloadFloats(cpu, cwO, wAct * wR);
                const std::vector<float> mmGot = downloadFloats(gpu, gwO, wAct * wR);
                float mmMaxRef                 = 1.0F;
                for (float v : mmRef)
                    mmMaxRef = std::max(mmMaxRef, std::abs(v));
                checkParity(mmGot, mmRef, "sub4 wmma moeGroupedMatMul parity", std::max(2e-2F, 5e-3F * mmMaxRef));
                (void)cpu.free(cg);
                (void)cpu.free(cu);
                (void)gpu.free(gg);
                (void)gpu.free(gu);
            }
            for (auto id : { cwX, cwIds, cwOff, cwSl, cwO })
                (void)cpu.free(id);
            for (auto id : { gwX, gwIds, gwOff, gwSl, gwO })
                (void)gpu.free(id);
        }

        // Small-block MoE types (IQ4_NL 32-elem / Q2_0 64-elem, cols = 640 not divisible by 256).
        {
            constexpr std::size_t qR    = 128;
            constexpr std::size_t qC    = 640;
            constexpr std::size_t qExp  = 4;
            constexpr std::size_t qToks = 3;
            constexpr std::size_t qTopK = 2;
            constexpr std::size_t qAct  = qToks * qTopK;
            std::vector<float> qX(qToks * qC);
            for (std::size_t i = 0; i < qX.size(); ++i)
                qX[i] = 0.05F * std::sin(static_cast<float>(i) * 0.13F + 0.2F);
            const std::vector<std::uint32_t> qIds { 0U, 2U, 1U, 3U, 2U, 0U };
            const std::vector<std::int32_t> qRemap { 0, -1, 1, -1 };
            auto cqX   = uploadFloats(cpu, qX);
            auto cqIds = *cpu.allocate(qAct * sizeof(std::uint32_t));
            auto cqOff = *cpu.allocate((qExp + 1) * sizeof(std::uint32_t));
            auto cqSl  = *cpu.allocate(qAct * sizeof(std::uint32_t));
            auto cqO   = *cpu.allocate(qAct * qR * sizeof(float));
            expect(cpu.upload(cqIds, std::as_bytes(std::span(qIds))).has_value()
                    && cpu.moeBuildExpertSchedule(cqOff, cqSl, cqIds, qAct, qExp).has_value(),
                "qblock cpu schedule ok");
            auto gqX   = uploadFloats(gpu, qX);
            auto gqIds = *gpu.allocate(qAct * sizeof(std::uint32_t));
            auto gqRm  = *gpu.allocate(qExp * sizeof(std::int32_t));
            auto gqOff = *gpu.allocate((qExp + 1) * sizeof(std::uint32_t));
            auto gqSl  = *gpu.allocate(qAct * sizeof(std::uint32_t));
            auto gqO   = *gpu.allocate(qAct * qR * sizeof(float));
            expect(gpu.upload(gqIds, std::as_bytes(std::span(qIds))).has_value()
                    && gpu.upload(gqRm, std::as_bytes(std::span(qRemap))).has_value()
                    && gpu.moeBuildExpertSchedule(gqOff, gqSl, gqIds, qAct, qExp).has_value(),
                "qblock gpu schedule ok");
            for (const gguf::TensorType qt : { gguf::TensorType::IQ4_NL, gguf::TensorType::Q2_0 }) {
                const std::size_t bElems = (qt == gguf::TensorType::IQ4_NL) ? 32U : 64U;
                const std::size_t wBytes = qExp * qR * (qC / bElems) * 18U;
                std::vector<std::byte> wh(wBytes);
                for (std::size_t i = 0; i < wBytes; ++i)
                    wh[i] = static_cast<std::byte>((i * 23U + 11U) & 0xFFU);
                for (std::size_t off = 0; off < wBytes; off += 18U) {
                    const std::uint16_t d = (qt == gguf::TensorType::IQ4_NL) ? 0x2C00U : 0x3800U;
                    std::memcpy(wh.data() + off, &d, sizeof(d));
                }
                const std::size_t eBytes = qR * (qC / bElems) * 18U;
                std::vector<std::byte> wv(2U * eBytes);
                std::memcpy(wv.data(), wh.data(), eBytes);
                std::memcpy(wv.data() + eBytes, wh.data() + 2U * eBytes, eBytes);
                auto cw  = *cpu.allocate(wBytes);
                auto gw  = *gpu.allocate(wBytes);
                auto gwv = *gpu.allocate(wv.size());
                auto gwh = *gpu.allocateTiered(wBytes, compute::MemoryTier::PinnedHostZeroCopy, true);
                expect(cpu.upload(cw, wh).has_value() && gpu.upload(gw, wh).has_value()
                        && gpu.upload(gwv, wv).has_value() && gpu.upload(gwh, wh).has_value(),
                    "qblock upload ok");
                expect(cpu.moeMatVec({ cqO, cw, qt, cqX, cqIds, qR, qC, qAct, false, qTopK }).has_value()
                        && gpu.moeMatVec({ gqO, gw, qt, gqX, gqIds, qR, qC, qAct, false, qTopK }).has_value(),
                    "qblock moeMatVec ok");
                const std::vector<float> mvRef = downloadFloats(cpu, cqO, qAct * qR);
                const std::vector<float> mvGot = downloadFloats(gpu, gqO, qAct * qR);
                checkParity(mvGot, mvRef, "qblock moeMatVec parity", 1e-3F);
                expect(gpu.moeMatVecTiered({ gqO, gwv, gwh, gqRm, qt, gqX, gqIds, qR, qC, qAct, false, qTopK })
                           .has_value(),
                    "qblock moeMatVecTiered ok");
                checkParity(downloadFloats(gpu, gqO, qAct * qR), mvRef, "qblock moeMatVecTiered parity", 1e-3F);
                expect(gpu.moeGroupedMatMul({ gqO, gw, qt, gqX, gqIds, gqOff, gqSl, qR, qC, qExp, qAct, qTopK })
                           .has_value(),
                    "qblock moeGroupedMatMul ok");
                float maxRef = 1.0F;
                for (float v : mvRef)
                    maxRef = std::max(maxRef, std::abs(v));
                checkParity(downloadFloats(gpu, gqO, qAct * qR), mvRef, "qblock moeGroupedMatMul parity",
                    std::max(2e-2F, 5e-3F * maxRef));
                // Tiered grouped CSR-dedup (small activeCount) and all-cold remap parity.
                const std::vector<std::int32_t> qColdRemap { -1, -2, -3, -4 };
                auto gqColdRm = *gpu.allocate(qColdRemap.size() * sizeof(std::int32_t));
                expect(gpu.upload(gqColdRm, std::as_bytes(std::span(qColdRemap))).has_value(), "qblock cold remap ok");
                expect(gpu.moeGroupedMatMul(
                              { gqO, gwv, qt, gqX, gqIds, gqOff, gqSl, qR, qC, qExp, qAct, qTopK, gwh, gqColdRm })
                           .has_value(),
                    "qblock tiered moeGroupedMatMul cold ok");
                checkParity(downloadFloats(gpu, gqO, qAct * qR), mvRef, "qblock tiered moeGroupedMatMul cold parity",
                    std::max(2e-2F, 5e-3F * maxRef));
                (void)gpu.free(gqColdRm);
                (void)cpu.free(cw);
                (void)gpu.free(gw);
                (void)gpu.free(gwv);
                (void)gpu.free(gwh);
            }
            for (auto id : { cqX, cqIds, cqOff, cqSl, cqO })
                (void)cpu.free(id);
            for (auto id : { gqX, gqIds, gqRm, gqOff, gqSl, gqO })
                (void)gpu.free(id);
        }

        // Tiered grouped WMMA (active >= numExperts) and CSR-dedup (active < numExperts) parity on Q4_K, IQ2_S, Q2_0.
        {
            constexpr std::size_t tExp  = 8;
            constexpr std::size_t tR    = 64;
            constexpr std::size_t tC    = 256;
            constexpr std::size_t tTopK = 2;
            const std::vector<std::int32_t> tMixedRm { 0, -2, 1, -4, 2, -6, 3, -8 };
            auto gRm = *gpu.allocate(tMixedRm.size() * sizeof(std::int32_t));
            expect(gpu.upload(gRm, std::as_bytes(std::span(tMixedRm))).has_value(), "tiered grouped remap ok");
            for (const std::size_t tToks : { std::size_t { 3 }, std::size_t { 32 } }) {
                const std::size_t tAct = tToks * tTopK;
                std::vector<float> tx(tToks * tC);
                std::vector<std::uint32_t> tIds(tAct);
                for (std::size_t i = 0; i < tx.size(); ++i)
                    tx[i] = 0.04F * std::cos(static_cast<float>(i) * 0.09F);
                for (std::size_t k = 0; k < tAct; ++k)
                    tIds[k] = static_cast<std::uint32_t>(k % tExp);
                auto cX   = uploadFloats(cpu, tx);
                auto gX   = uploadFloats(gpu, tx);
                auto cIds = *cpu.allocate(tAct * sizeof(std::uint32_t));
                auto gIds = *gpu.allocate(tAct * sizeof(std::uint32_t));
                auto gOff = *gpu.allocate((tExp + 1) * sizeof(std::uint32_t));
                auto gSl  = *gpu.allocate(tAct * sizeof(std::uint32_t));
                auto cO   = *cpu.allocate(tAct * tR * sizeof(float));
                auto gO   = *gpu.allocate(tAct * tR * sizeof(float));
                expect(cpu.upload(cIds, std::as_bytes(std::span(tIds))).has_value()
                        && gpu.upload(gIds, std::as_bytes(std::span(tIds))).has_value()
                        && gpu.moeBuildExpertSchedule(gOff, gSl, gIds, tAct, tExp).has_value(),
                    "tiered grouped schedule ok");
                const std::size_t q4ExpB = tR * (tC / 256) * sizeof(gguf::BlockQ4K);
                std::vector<std::byte> q4All(tExp * q4ExpB);
                for (std::size_t i = 0; i < q4All.size(); ++i)
                    q4All[i] = static_cast<std::byte>((i * 17U + 5U) & 0xFFU);
                for (std::size_t off = 0; off < q4All.size(); off += sizeof(gguf::BlockQ4K)) {
                    const std::uint16_t d    = 0x3400U;
                    const std::uint16_t dmin = 0x2C00U;
                    std::memcpy(q4All.data() + off, &d, sizeof(d));
                    std::memcpy(q4All.data() + off + 2U, &dmin, sizeof(dmin));
                }
                std::vector<std::byte> q4Hot(4 * q4ExpB);
                for (std::size_t h = 0; h < 4; ++h)
                    std::memcpy(q4Hot.data() + h * q4ExpB, q4All.data() + (h * 2) * q4ExpB, q4ExpB);
                auto cW  = *cpu.allocate(q4All.size());
                auto gWv = *gpu.allocate(q4Hot.size());
                auto gWh = *gpu.allocateTiered(q4All.size(), compute::MemoryTier::PinnedHostZeroCopy, true);
                expect(cpu.upload(cW, q4All).has_value() && gpu.upload(gWv, q4Hot).has_value()
                        && gpu.upload(gWh, q4All).has_value(),
                    "tiered grouped Q4_K upload ok");
                expect(cpu.moeFusedSwiGlu({ cO, cW, cW, gguf::TensorType::Q4_K, cX, cIds, tR, tC, tAct, tTopK })
                            .has_value()
                        && gpu
                            .moeGroupedFusedSwiGlu({ gO, gWv, gWv, gguf::TensorType::Q4_K, gX, gIds, gOff, gSl, tR, tC,
                                tExp, tAct, tTopK, gWh, gWh, gRm })
                            .has_value(),
                    "tiered grouped Q4_K SwiGLU ok");
                const std::vector<float> refS = downloadFloats(cpu, cO, tAct * tR);
                float maxS                    = 1.0F;
                for (float v : refS)
                    maxS = std::max(maxS, std::abs(v));
                checkParity(downloadFloats(gpu, gO, tAct * tR), refS, "tiered grouped Q4_K SwiGLU parity",
                    std::max(2e-2F, 5e-3F * maxS));
                expect(
                    cpu.moeMatVec({ cO, cW, gguf::TensorType::Q4_K, cX, cIds, tR, tC, tAct, false, tTopK }).has_value()
                        && gpu
                            .moeGroupedMatMul({ gO, gWv, gguf::TensorType::Q4_K, gX, gIds, gOff, gSl, tR, tC, tExp,
                                tAct, tTopK, gWh, gRm })
                            .has_value(),
                    "tiered grouped Q4_K matmul ok");
                const std::vector<float> refM = downloadFloats(cpu, cO, tAct * tR);
                float maxM                    = 1.0F;
                for (float v : refM)
                    maxM = std::max(maxM, std::abs(v));
                checkParity(downloadFloats(gpu, gO, tAct * tR), refM, "tiered grouped Q4_K matmul parity",
                    std::max(2e-2F, 5e-3F * maxM));
                (void)cpu.free(cW);
                (void)gpu.free(gWv);
                (void)gpu.free(gWh);
                const std::size_t iq2RowB = static_cast<std::size_t>(
                    *gguf::computeTensorByteSize(gguf::TensorType::IQ2_S, std::array<std::uint64_t, 1> { tC }));
                const std::size_t iq2ExpB = tR * iq2RowB;
                std::vector<std::byte> iq2All(tExp * iq2ExpB);
                for (std::size_t i = 0; i < iq2All.size(); ++i)
                    iq2All[i] = static_cast<std::byte>((i * 13U + 7U) & 0xFFU);
                for (std::size_t off = 0; off < iq2All.size(); off += iq2RowB) {
                    const std::uint16_t d = 0x3400U;
                    std::memcpy(iq2All.data() + off, &d, sizeof(d));
                }
                std::vector<std::byte> iq2Hot(4 * iq2ExpB);
                for (std::size_t h = 0; h < 4; ++h)
                    std::memcpy(iq2Hot.data() + h * iq2ExpB, iq2All.data() + (h * 2) * iq2ExpB, iq2ExpB);
                auto cIq  = *cpu.allocate(iq2All.size());
                auto gIqv = *gpu.allocate(iq2Hot.size());
                auto gIqh = *gpu.allocateTiered(iq2All.size(), compute::MemoryTier::PinnedHostZeroCopy, true);
                expect(cpu.upload(cIq, iq2All).has_value() && gpu.upload(gIqv, iq2Hot).has_value()
                        && gpu.upload(gIqh, iq2All).has_value(),
                    "tiered grouped IQ2_S upload ok");
                expect(cpu.moeFusedSwiGlu({ cO, cIq, cIq, gguf::TensorType::IQ2_S, cX, cIds, tR, tC, tAct, tTopK })
                            .has_value()
                        && gpu
                            .moeGroupedFusedSwiGlu({ gO, gIqv, gIqv, gguf::TensorType::IQ2_S, gX, gIds, gOff, gSl, tR,
                                tC, tExp, tAct, tTopK, gIqh, gIqh, gRm })
                            .has_value(),
                    "tiered grouped IQ2_S SwiGLU ok");
                const std::vector<float> refIq = downloadFloats(cpu, cO, tAct * tR);
                float maxIq                    = 1.0F;
                for (float v : refIq)
                    maxIq = std::max(maxIq, std::abs(v));
                checkParity(downloadFloats(gpu, gO, tAct * tR), refIq, "tiered grouped IQ2_S SwiGLU parity",
                    std::max(2e-2F, 5e-3F * maxIq));
                (void)cpu.free(cIq);
                (void)gpu.free(gIqv);
                (void)gpu.free(gIqh);
                const std::size_t q2ExpB = tR * (tC / 64) * 18U;
                std::vector<std::byte> q2All(tExp * q2ExpB);
                for (std::size_t i = 0; i < q2All.size(); ++i)
                    q2All[i] = static_cast<std::byte>((i * 19U + 3U) & 0xFFU);
                for (std::size_t off = 0; off < q2All.size(); off += 18U) {
                    const std::uint16_t d = 0x3800U;
                    std::memcpy(q2All.data() + off, &d, sizeof(d));
                }
                std::vector<std::byte> q2Hot(4 * q2ExpB);
                for (std::size_t h = 0; h < 4; ++h)
                    std::memcpy(q2Hot.data() + h * q2ExpB, q2All.data() + (h * 2) * q2ExpB, q2ExpB);
                auto cQ2  = *cpu.allocate(q2All.size());
                auto gQ2v = *gpu.allocate(q2Hot.size());
                auto gQ2h = *gpu.allocateTiered(q2All.size(), compute::MemoryTier::PinnedHostZeroCopy, true);
                expect(cpu.upload(cQ2, q2All).has_value() && gpu.upload(gQ2v, q2Hot).has_value()
                        && gpu.upload(gQ2h, q2All).has_value(),
                    "tiered grouped Q2_0 upload ok");
                expect(
                    cpu.moeMatVec({ cO, cQ2, gguf::TensorType::Q2_0, cX, cIds, tR, tC, tAct, false, tTopK }).has_value()
                        && gpu
                            .moeGroupedMatMul({ gO, gQ2v, gguf::TensorType::Q2_0, gX, gIds, gOff, gSl, tR, tC, tExp,
                                tAct, tTopK, gQ2h, gRm })
                            .has_value(),
                    "tiered grouped Q2_0 matmul ok");
                const std::vector<float> refQ2 = downloadFloats(cpu, cO, tAct * tR);
                float maxQ2                    = 1.0F;
                for (float v : refQ2)
                    maxQ2 = std::max(maxQ2, std::abs(v));
                checkParity(downloadFloats(gpu, gO, tAct * tR), refQ2, "tiered grouped Q2_0 matmul parity",
                    std::max(2e-2F, 5e-3F * maxQ2));
                for (auto id : { cQ2, cX, cIds, cO })
                    (void)cpu.free(id);
                for (auto id : { gQ2v, gQ2h, gX, gIds, gOff, gSl, gO })
                    (void)gpu.free(id);
            }
            (void)gpu.free(gRm);
        }
    }

    // Batched argmaxBatch, topKSelectBatch (with threshold gate across > 1024 vocab), and coalesced matMatF32 parity.
    {
        constexpr std::size_t bRows  = 3;
        constexpr std::size_t bVocab = 2048;
        constexpr std::size_t bTopK  = 16;
        std::vector<float> logitsHost(bRows * bVocab);
        for (std::size_t r = 0; r < bRows; ++r) {
            for (std::size_t c = 0; c < bVocab; ++c)
                logitsHost[r * bVocab + c] = std::sin(static_cast<float>(r * 131 + c) * 0.017F);
            // Plant sharp late-tile maxima to exercise threshold-gated stage-1 top-K sorting.
            logitsHost[r * bVocab + 1700 + r * 37] = 10.0F + static_cast<float>(r);
            logitsHost[r * bVocab + 1900 - r * 19] = 9.5F;
        }
        auto gLogits = uploadFloats(gpu, logitsHost);
        auto gArgV   = *gpu.allocate(bRows * sizeof(float));
        auto gArgI   = *gpu.allocate(bRows * sizeof(std::uint32_t));
        expect(gpu.argmaxBatch({ gArgV, gArgI, gLogits, bVocab, bRows }).has_value(), "argmaxBatch ok");
        const std::vector<float> argV = downloadFloats(gpu, gArgV, bRows);
        std::vector<std::uint32_t> argI(bRows);
        expect(gpu.download(gArgI, std::as_writable_bytes(std::span(argI))).has_value(), "download argmaxBatch ids");
        for (std::size_t r = 0; r < bRows; ++r) {
            const std::uint32_t expectedId = static_cast<std::uint32_t>(1700 + r * 37);
            expect(argI[r] == expectedId, "argmaxBatch winner index parity");
            expect(approx(argV[r], 10.0F + static_cast<float>(r), 1e-5F), "argmaxBatch winner value parity");
        }
        auto gTopV = *gpu.allocate(bRows * bTopK * sizeof(float));
        auto gTopI = *gpu.allocate(bRows * bTopK * sizeof(std::uint32_t));
        expect(gpu.topKSelectBatch({ gTopV, gTopI, gLogits, bVocab, bTopK, bRows }).has_value(), "topKSelectBatch ok");
        const std::vector<float> topV = downloadFloats(gpu, gTopV, bRows * bTopK);
        std::vector<std::uint32_t> topI(bRows * bTopK);
        expect(gpu.download(gTopI, std::as_writable_bytes(std::span(topI))).has_value(), "download topKBatch ids");
        for (std::size_t r = 0; r < bRows; ++r) {
            expect(topI[r * bTopK] == static_cast<std::uint32_t>(1700 + r * 37), "topKBatch rank 0 id parity");
            expect(topI[r * bTopK + 1] == static_cast<std::uint32_t>(1900 - r * 19), "topKBatch rank 1 id parity");
            expect(approx(topV[r * bTopK], 10.0F + static_cast<float>(r), 1e-5F), "topKBatch rank 0 val parity");
        }
        for (auto id : { gLogits, gArgV, gArgI, gTopV, gTopI })
            (void)gpu.free(id);

        constexpr std::size_t fRows = 70, fCols = 96, fBatch = 35;
        std::vector<float> fw(fRows * fCols), fx(fBatch * fCols);
        for (std::size_t i = 0; i < fw.size(); ++i)
            fw[i] = std::cos(static_cast<float>(i) * 0.031F);
        for (std::size_t i = 0; i < fx.size(); ++i)
            fx[i] = std::sin(static_cast<float>(i) * 0.023F);
        auto cfw = uploadFloats(cpu, fw), cfx = uploadFloats(cpu, fx),
             cfo = *cpu.allocate(fBatch * fRows * sizeof(float));
        auto gfw = uploadFloats(gpu, fw), gfx = uploadFloats(gpu, fx),
             gfo = *gpu.allocate(fBatch * fRows * sizeof(float));
        expect(cpu.matMatF32({ cfo, cfw, cfx, fRows, fCols, fBatch }).has_value()
                && gpu.matMatF32({ gfo, gfw, gfx, fRows, fCols, fBatch }).has_value(),
            "coalesced matMatF32 ok");
        checkParity(downloadFloats(gpu, gfo, fBatch * fRows), downloadFloats(cpu, cfo, fBatch * fRows),
            "coalesced matMatF32 parity", 1e-3F);
        for (auto id : { cfw, cfx, cfo })
            (void)cpu.free(id);
        for (auto id : { gfw, gfx, gfo })
            (void)gpu.free(id);

        // Strided hcStreamMeanStrided parity (interleaved [batch, 5 * h] for batch=4 and batch=17).
        constexpr std::size_t sHc = 4U, sH = 32U, sTargets = 5U;
        for (const std::size_t sBatch : { std::size_t { 4U }, std::size_t { 17U } }) {
            std::vector<float> sRes(sBatch * sHc * sH);
            for (std::size_t i = 0U; i < sRes.size(); ++i)
                sRes[i] = 0.25F * static_cast<float>(static_cast<int>(i % 19U) - 9);
            const std::size_t outElems = sBatch * sTargets * sH;
            std::vector<float> zeros(outElems, -1.0F);
            auto cRes = uploadFloats(cpu, sRes), cDst = uploadFloats(cpu, zeros);
            auto gRes = uploadFloats(gpu, sRes), gDst = uploadFloats(gpu, zeros);
            for (std::size_t slot = 0U; slot < sTargets; ++slot) {
                expect(cpu.hcStreamMeanStrided({ cDst, cRes, sHc, sH, sTargets * sH, slot * sH, sBatch }).has_value()
                        && gpu.hcStreamMeanStrided({ gDst, gRes, sHc, sH, sTargets * sH, slot * sH, sBatch })
                            .has_value(),
                    "hcStreamMeanStrided ok");
            }
            checkParity(downloadFloats(gpu, gDst, outElems), downloadFloats(cpu, cDst, outElems),
                "hcStreamMeanStrided parity", 1e-4F);
            (void)cpu.free(cRes);
            (void)cpu.free(cDst);
            (void)gpu.free(gRes);
            (void)gpu.free(gDst);
        }

        // uploadAsync + direct cached download round-trip for inline (16 KiB) and pinned DMA (256 KiB).
        for (const std::size_t nFloats : { std::size_t { 4096U }, std::size_t { 65536U } }) {
            std::vector<float> src(nFloats);
            for (std::size_t i = 0U; i < nFloats; ++i)
                src[i] = static_cast<float>((i * 7U) % 251U) * 0.125F;
            auto gBuf = *gpu.allocate(nFloats * sizeof(float));
            expect(gpu.uploadAsync(gBuf, std::as_bytes(std::span(src))).has_value(), "uploadAsync round-trip ok");
            expect(gpu.flush().has_value(), "uploadAsync flush ok");
            std::vector<float> dst(nFloats, -1.0F);
            expect(gpu.download(gBuf, std::as_writable_bytes(std::span(dst))).has_value(), "direct download ok");
            checkParity(dst, src, "uploadAsync+download parity", 0.0F);
            (void)gpu.free(gBuf);
        }
    }

    expect(gpu.liveBufferCount() == 0, "no leaked OpenCL buffers");
}

/// @brief Verifies simultaneous dual-GPU initialisation and basic compute parity when >= 2 GPUs exist (`REQ-008`,
/// `OCL-001`, `OCL-003`).
/// @throws None (aborts via `expect` on assertion failure).
void testMultiDeviceIfAvailable()
{
    const std::size_t count = opencl::OpenCLBackend::enumerateDeviceCount();
    if (count < 2)
        return;

    auto dev0Res = opencl::OpenCLBackend::create(opencl::DeviceSelection { .deviceIndex = 0 });
    auto dev1Res = opencl::OpenCLBackend::create(opencl::DeviceSelection { .deviceIndex = 1 });
    expect(dev0Res.has_value() && dev1Res.has_value(), "open two concurrent OpenCL devices");
    auto& dev0 = **dev0Res;
    auto& dev1 = **dev1Res;

    const std::vector<float> a { 1.0F, 2.0F, 3.0F, 4.0F };
    const std::vector<float> b { 10.0F, 20.0F, 30.0F, 40.0F };
    auto ga = uploadFloats(dev1, a);
    auto gb = uploadFloats(dev1, b);
    auto gd = *dev1.allocate(a.size() * sizeof(float));
    expect(dev1.add(gd, ga, gb, a.size()).has_value(), "device 1 add ok");
    const auto got = downloadFloats(dev1, gd, a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        expect(approx(got[i], a[i] + b[i]), "device 1 add parity");
    (void)dev1.free(ga);
    (void)dev1.free(gb);
    (void)dev1.free(gd);
    expect(dev0.liveBufferCount() == 0 && dev1.liveBufferCount() == 0, "no leaked buffers across dual OpenCL devices");
}

/// @brief Check pool ties and incomplete tails across several wave and workgroup boundaries.
/// @details One late pool outranks all equal earlier pools. Preserve position order under `OCL-005-15`.
/// @param[in,out] backend Reference or device backend for this selection.
/// @param[in] length Sequence length including the final partial pool.
/// @throws std::bad_alloc on host allocation failure.
/// @satisfies OCL-005-15
void checkPoolOrder(compute::Backend& backend, std::size_t length)
{
    constexpr std::size_t ratio    = 4;
    constexpr std::size_t top      = 2048;
    constexpr std::size_t dim      = 128;
    constexpr std::size_t heads    = 4;
    constexpr std::size_t capacity = top + ratio - 1;
    const std::size_t pools        = length / ratio;
    std::vector<std::uint16_t> keys(pools * dim, 0);
    keys[(pools - 1) * dim] = 0x3c00U;
    const auto cache        = backend.allocate(keys.size() * sizeof(std::uint16_t));
    const auto indices      = backend.allocate(capacity * sizeof(std::uint32_t));
    const auto count        = backend.allocate(sizeof(std::uint32_t));
    ASSERT_TRUE(cache && indices && count);
    ASSERT_TRUE(backend.upload(*cache, std::as_bytes(std::span(keys))));
    const auto query = uploadFloats(backend, std::vector<float>(heads * dim, 1.0F));
    ASSERT_TRUE(
        backend.qsaScoreAndSelectTopK({ *indices, *count, query, *cache, length - 1, 1, heads, dim, ratio, top }));
    std::uint32_t size = 0;
    std::array<std::uint32_t, capacity> result {};
    ASSERT_TRUE(backend.download(*count, std::as_writable_bytes(std::span(&size, 1))));
    ASSERT_TRUE(backend.download(*indices, std::as_writable_bytes(std::span(result))));
    ASSERT_EQ(size, std::min(pools, top / ratio) * ratio + length % ratio);
    for (std::size_t i = 0; i < size; ++i) {
        const std::size_t skipped = i < top - ratio ? 0 : length - size;
        ASSERT_EQ(result.at(i), i + skipped);
    }
    EXPECT_TRUE(backend.free(query));
    EXPECT_TRUE(backend.free(*cache));
    EXPECT_TRUE(backend.free(*indices));
    EXPECT_TRUE(backend.free(*count));
}

} // namespace

/// @brief Check ownership, wraparound and event failures with a delayed mock queue.
/// @details `OCL-003-26` protects both submitted spans until the last event completes.
TEST(OpenCLTest, StagedWrites)
{
    static unsigned writes, waits, releases;
    static bool failWait, failWrite;
    static int event;
    static const void* submitted;
    writes = waits = releases = 0;
    failWait = failWrite = false;
    opencl::ApiTable api {};
    api.enqueueWriteBuffer
        = [](opencl::ClCommandQueue, opencl::ClMem, opencl::ClBool blocking, std::size_t offset, std::size_t size,
              const void* ptr, opencl::ClUInt, const opencl::ClEvent*, opencl::ClEvent* out) -> opencl::ClInt {
        EXPECT_EQ(blocking, opencl::clFalse);
        EXPECT_EQ(offset, 0U);
        EXPECT_EQ(size, 4U);
        if (failWrite)
            return -1;
        submitted = ptr;
        ++writes;
        *out = reinterpret_cast<opencl::ClEvent>(&event);
        return opencl::clSuccess;
    };
    api.waitForEvents = [](opencl::ClUInt, const opencl::ClEvent*) -> opencl::ClInt {
        ++waits;
        return failWait ? -1 : opencl::clSuccess;
    };
    api.releaseEvent = [](opencl::ClEvent) -> opencl::ClInt {
        ++releases;
        return opencl::clSuccess;
    };
    opencl::detail::StagedWrites state {};
    std::array<std::byte, 8> storage {};
    std::array<std::byte, 4> row { std::byte { 1 } };
    const auto append = [&] { return state.append(api, nullptr, nullptr, storage, row); };
    EXPECT_FALSE(state.append(api, nullptr, nullptr, std::span(storage).first(3), row));
    ASSERT_TRUE(append());
    EXPECT_EQ(submitted, storage.data());
    row[0]    = std::byte { 2 };
    failWrite = true;
    EXPECT_FALSE(append());
    EXPECT_EQ(releases, 0U);
    failWrite = false;
    ASSERT_TRUE(append());
    EXPECT_EQ(submitted, storage.data() + 4);
    EXPECT_EQ(releases, 1U);
    EXPECT_EQ(waits, 0U);
    row[0]   = std::byte { 3 };
    failWait = true;
    EXPECT_FALSE(append());
    EXPECT_EQ(writes, 2U);
    EXPECT_EQ(storage[0], std::byte { 1 });
    EXPECT_EQ(storage[4], std::byte { 2 });
    failWait = false;
    ASSERT_TRUE(append());
    EXPECT_EQ(storage[0], row[0]);
    ASSERT_TRUE(state.drain(api));
    ASSERT_TRUE(state.drain(api));
    EXPECT_EQ(waits, 3U);
    EXPECT_EQ(releases, 3U);
    ASSERT_TRUE(append());
    state.retireCompleted(api);
    state.retireCompleted(api);
    ASSERT_TRUE(append());
    EXPECT_EQ(submitted, storage.data());
    EXPECT_EQ(waits, 3U);
    state.retireCompleted(api);
    EXPECT_EQ(releases, 5U);
}

/// @brief Check ordered single-key submissions across ring and pool boundaries.
/// @details `OCL-003-25` and `OCL-002-18` preserve each older slot until pooling finishes.
TEST(OpenCLTest, SingleKeySubmission)
{
    compute::QsaAppendAndPoolKeysParams p { { 1 }, { 2 }, { 3 }, { 4 }, 0, 1, 128, 4, 0, 10000.0F, 0, 1e-6F };
    for (const std::size_t ratio : { 1U, 2U, 4U, 8U }) {
        p.compressRatio = ratio;
        for (p.posStart = 0; p.posStart < 48; ++p.posStart) {
            const auto plan = opencl::detail::planKeySubmission(p);
            ASSERT_TRUE(plan);
            ASSERT_TRUE(plan->ringOffset);
            EXPECT_EQ(*plan->ringOffset, (p.posStart % 16) * 128 * sizeof(float));
            EXPECT_EQ(plan->poolEnd - plan->poolStart, ((p.posStart + 1) % ratio == 0) ? 1U : 0U);
            for (std::size_t old = plan->poolStart * ratio; old < p.posStart; ++old)
                EXPECT_NE(old % 16, p.posStart % 16);
        }
    }
}

/// @brief Check the batched path, aliases and invalid ranges before submission.
/// @details `OCL-003-25` requires a separate raw ring for the single-command path.
TEST(OpenCLTest, SingleKeyFallback)
{
    compute::QsaAppendAndPoolKeysParams p { { 1 }, { 2 }, { 3 }, { 4 }, 15, 18, 256, 4, 0, 10000.0F, 0, 1e-6F };
    const auto batch = opencl::detail::planKeySubmission(p);
    ASSERT_TRUE(batch);
    EXPECT_FALSE(batch->ringOffset);
    EXPECT_EQ(batch->poolStart, 3U);
    EXPECT_EQ(batch->poolEnd, 8U);
    p.batch = 1;
    for (const auto id : { p.idxKPoolCache, p.kRaw, p.kNorm }) {
        p.idxKRawRing    = id;
        const auto alias = opencl::detail::planKeySubmission(p);
        ASSERT_TRUE(alias);
        EXPECT_FALSE(alias->ringOffset);
    }
    p.idxKRawRing = { 2 };
    p.posStart    = std::numeric_limits<std::size_t>::max();
    EXPECT_FALSE(opencl::detail::planKeySubmission(p));
    p.posStart = 0;
    p.batch    = 0;
    EXPECT_FALSE(opencl::detail::planKeySubmission(p));
    p.batch  = 1;
    p.idxDim = 258;
    EXPECT_FALSE(opencl::detail::planKeySubmission(p));
    p.idxDim        = 128;
    p.compressRatio = 0;
    EXPECT_FALSE(opencl::detail::planKeySubmission(p));
}

/// @brief Check exact argument reuse and complete retries without a driver.
/// @details OCL-003-24. Record each setter index, including the failing argument.
TEST(OpenCLTest, DecodeBindings)
{
    static unsigned mask {};
    static bool fail {};
    opencl::ApiTable api {};
    api.setKernelArg = [](opencl::ClKernel, opencl::ClUInt index, std::size_t, const void*) -> opencl::ClInt {
        mask |= 1U << index;
        return (fail && (index == 1U)) ? -1 : opencl::clSuccess;
    };
    std::array<int, 4> objects {};
    const auto first  = reinterpret_cast<opencl::ClKernel>(&objects[0]);
    const auto second = reinterpret_cast<opencl::ClKernel>(&objects[1]);
    const auto a      = reinterpret_cast<opencl::ClMem>(&objects[2]);
    const auto b      = reinterpret_cast<opencl::ClMem>(&objects[3]);
    opencl::detail::KernelBindings<opencl::ClMem, opencl::ClUInt, float> bindings {};
    mask = 0;
    ASSERT_TRUE(bindings.bind(api, first, a, 32U, 0.0F));
    EXPECT_EQ(mask, 7U);
    mask = 0;
    ASSERT_TRUE(bindings.bind(api, first, a, 32U, 0.0F));
    EXPECT_EQ(mask, 0U);
    ASSERT_TRUE(bindings.bind(api, first, b, 32U, -0.0F));
    EXPECT_EQ(mask, 5U);
    mask = 0;
    fail = true;
    EXPECT_FALSE(bindings.bind(api, first, a, 64U, 1.0F));
    fail = false;
    EXPECT_EQ(mask, 3U);
    mask = 0;
    ASSERT_TRUE(bindings.bind(api, first, b, 32U, -0.0F));
    EXPECT_EQ(mask, 7U);
    mask = 0;
    ASSERT_TRUE(bindings.bind(api, second, b, 32U, -0.0F));
    EXPECT_EQ(mask, 7U);
    mask     = 0;
    bindings = {};
    ASSERT_TRUE(bindings.bind(api, second, b, 32U, -0.0F));
    EXPECT_EQ(mask, 7U);
}

/// @brief Verify the sparse pool selector on the host and on available OpenCL devices.
/// @details Exercise full selection, a late winner, tied zeros and incomplete tails (`OCL-005-15`).
TEST(OpenCLTest, SparsePoolOrder)
{
    const auto rdna                 = opencl::kernelSourcesForProfile("amd/gfx1200");
    constexpr std::string_view name = "__kernel void herald_amd_gfx1200_qsa_select_topk_pools(";
    ASSERT_FALSE(rdna.empty());
    ASSERT_NE(rdna.back().find(name), std::string_view::npos);
    for (const auto source : opencl::kernelSourcesForProfile("generic"))
        EXPECT_EQ(source.find(name), std::string_view::npos);

    compute::CpuBackend cpu;
    constexpr std::array<std::size_t, 5> lengths { 2047, 2051, 2052, 5319, 8192 };
    for (const auto length : lengths)
        checkPoolOrder(cpu, length);
    if (opencl::OpenCLBackend::enumerateDeviceCount({}) == 0)
        return;
    auto device = opencl::OpenCLBackend::create({});
    ASSERT_TRUE(device);
    for (const auto length : lengths)
        checkPoolOrder(**device, length);
}

/// @brief Verify every signed Q4_0 level at both ends of each 256-element head.
/// @details OCL-005-26 preserves GGUF Q4_0 nibble order with paired, two-byte aligned loads.
TEST(OpenCLTest, SparseBatchPackedFragments)
{
    for (unsigned int part = 0; part < 64; ++part) {
        const unsigned int block  = (part >> 3) * 18U;
        const unsigned int offset = block + 2U + 4U * (part & 3U);
        ASSERT_EQ(offset % 2U, 0U);
        ASSERT_LE(offset + 4U, block + 18U);
        ASSERT_LE(block + 18U, 144U);
        for (unsigned int byte = 0; byte < 4; ++byte) {
            const unsigned int col = part * 4U + byte;
            EXPECT_EQ(offset + byte, (col / 32U) * 18U + 2U + col % 16U);
            for (unsigned int value = 0; value < 256; ++value) {
                const unsigned int bits     = 8U * byte;
                const unsigned int packed   = (value << bits) | ~(255U << bits);
                const unsigned int levels   = (packed >> (part & 4U)) & 0x0f0f0f0fU;
                const unsigned int original = (col % 32U < 16U) ? (value & 15U) : (value >> 4);
                EXPECT_EQ((levels >> bits) & 255U, original);
            }
        }
    }
}

/// @brief Verify sparse tile producers for every final tile length.
/// @details OCL-005-26 requires one writer per consumed fragment and no selected index outside the valid range.
TEST(OpenCLTest, SparseBatchTileOwnership)
{
    constexpr unsigned int width = 8;
    for (unsigned int count = 0; count <= width * 2U + 1U; ++count) {
        unsigned int consumed = 0;
        for (unsigned int base = 0; base < count; base += width) {
            const unsigned int span = std::min(width, count - base);
            std::array<unsigned int, width * 128U> writes {};
            for (unsigned int lid = 0; lid < 256U; ++lid) {
                for (unsigned int j = lid >> 7; j < span; j += 2U) {
                    ASSERT_LT(base + j, count);
                    ++writes.at(j * 128U + (lid & 127U));
                }
            }
            for (unsigned int j = 0; j < span; ++j) {
                EXPECT_EQ(base + j, consumed);
                ++consumed;
                for (unsigned int item = 0; item < 128U; ++item)
                    EXPECT_EQ(writes.at(j * 128U + item), 1U);
            }
        }
        EXPECT_EQ(consumed, count);
    }
}

/// @brief Verify the packed sparse branch and both workgroup barriers.
/// @details OCL-005-26 and OCL-005-14 preserve valid prefix loads, score reduction and ordered softmax updates.
TEST(OpenCLTest, SparseBatchSelectedRange)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto source = sources.back();
    const auto start  = source.find("__kernel void herald_amd_gfx1200_gqa_batch_sparse(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = source.find("else if (waves_per_wg == 1u)", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto path = source.substr(start, end - start);
    std::size_t pos = 0;
    for (const auto token : { "tile[8 * 128]", "kv_type == 3u && waves_per_wg == 8u", "min(8u, count - base)",
             "j < span", "tok_idx[base + j]", "sparse_q4(cache, head_off, item & 63u)", "barrier(CLK_LOCAL_MEM_FENCE)",
             "j < span", "sparse_sum(", "fma(running_denom, rescale, w)", "tile[idx + 96u]",
             "barrier(CLK_LOCAL_MEM_FENCE)", "base += span" }) {
        pos = path.find(token, pos);
        ASSERT_NE(pos, std::string_view::npos) << token;
    }
}

/// @brief Check every sparse score exchange against its ordered Wave32 partner.
/// @details The score feeds every lane, including the upper half of each row (`OCL-005-14`).
TEST(OpenCLTest, SparseScorePartners)
{
    const auto rdna = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(rdna.empty());
    const std::size_t start = rdna.back().find("static inline float herald_amd_gfx1200_sparse_sum(");
    ASSERT_NE(start, std::string_view::npos);
    const auto body = rdna.back().substr(start, rdna.back().find('}', start) - start);
    std::size_t pos = 0;
    for (const auto control : { "lane ^ 16u", "0x128", "0x141", "0x1b", "0x4e", "0xb1" }) {
        pos = body.find(control, pos);
        ASSERT_NE(pos, std::string_view::npos);
    }
    for (unsigned lane = 0; lane < 32; ++lane) {
        const unsigned row      = lane & ~15U;
        const unsigned quad     = lane & ~3U;
        const unsigned reversed = quad + ((0x1bU >> (2U * (lane & 3U))) & 3U);
        EXPECT_EQ(row + ((lane + 8U) & 15U), lane ^ 8U);
        EXPECT_EQ((reversed & ~7U) + 7U - (reversed & 7U), lane ^ 4U);
        EXPECT_EQ(quad + ((0x4eU >> (2U * (lane & 3U))) & 3U), lane ^ 2U);
        EXPECT_EQ(quad + ((0xb1U >> (2U * (lane & 3U))) & 3U), lane ^ 1U);
    }
}

/// @brief Check release order, failure recovery and reuse of sparse scores.
/// @details `OCL-003-29` permits one application reference during growth.
TEST(OpenCLTest, SparseScoreLifetime)
{
    static int token {};
    static unsigned live {};
    live = 1U;
    opencl::ApiTable api {};
    opencl::ClMem buffer = reinterpret_cast<opencl::ClMem>(&token);
    std::size_t bytes    = 64U;
    using opencl::detail::ensureQsaScratch;
    EXPECT_TRUE(ensureQsaScratch(api, nullptr, buffer, bytes, 32U));
    EXPECT_FALSE(ensureQsaScratch(api, nullptr, buffer, bytes, 128U));
    api.releaseMemObject = [](opencl::ClMem) -> opencl::ClInt { return -1; };
    EXPECT_FALSE(ensureQsaScratch(api, nullptr, buffer, bytes, 128U));
    EXPECT_NE(buffer, nullptr);
    EXPECT_EQ(bytes, 64U);
    api.releaseMemObject = [](opencl::ClMem) -> opencl::ClInt {
        --live;
        return opencl::clSuccess;
    };
    api.createBuffer
        = [](opencl::ClContext, opencl::ClMemFlags, std::size_t size, void*, opencl::ClInt* error) -> opencl::ClMem {
        EXPECT_EQ(live, 0U);
        EXPECT_EQ(size, 128U);
        *error = -4;
        return nullptr;
    };
    EXPECT_FALSE(ensureQsaScratch(api, nullptr, buffer, bytes, 128U));
    EXPECT_EQ(bytes, 0U);
    EXPECT_EQ(buffer, nullptr);
    api.createBuffer
        = [](opencl::ClContext, opencl::ClMemFlags, std::size_t, void*, opencl::ClInt* error) -> opencl::ClMem {
        ++live;
        *error = opencl::clSuccess;
        return reinterpret_cast<opencl::ClMem>(&token);
    };
    EXPECT_TRUE(ensureQsaScratch(api, nullptr, buffer, bytes, 128U));
    EXPECT_TRUE(ensureQsaScratch(api, nullptr, buffer, bytes, 128U));
    EXPECT_EQ(live, 1U);
    EXPECT_EQ(bytes, 128U);
    EXPECT_NE(buffer, nullptr);
}

/// @brief Check cold, incremental and near-limit score allocations.
/// @details OCL-003-28 bounds transient storage for the 131072-token prefill.
TEST(OpenCLTest, SparseScoreGrowth)
{
    using opencl::detail::scoreCapacity;
    constexpr std::size_t unit  = 1024U * 1024U;
    constexpr std::size_t limit = std::numeric_limits<std::size_t>::max();
    EXPECT_EQ(scoreCapacity(0, 3 * unit), 3 * unit);
    EXPECT_EQ(scoreCapacity(3 * unit, 4 * unit), 4 * unit);
    EXPECT_EQ(scoreCapacity(3 * unit, 5 * unit), 6 * unit);
    EXPECT_EQ(scoreCapacity(96 * unit, 97 * unit), 128 * unit);
    EXPECT_EQ(scoreCapacity(128 * unit, unit), 128 * unit);
    EXPECT_EQ(scoreCapacity(limit / 2 + 1, limit), limit);
    std::size_t capacity = 0;
    for (std::size_t chunk = 3; chunk <= 128; ++chunk) {
        capacity = scoreCapacity(capacity, chunk * unit);
        EXPECT_GE(capacity, chunk * unit);
        EXPECT_LE(capacity, 128 * unit);
    }
}

/// @brief Verify sparse launch geometry and fallback shapes.
/// @details Each wave writes one complete partial per split under OCL-003-16.
TEST(OpenCLTest, SparseWaveGroups)
{
    compute::GqaAttentionSparseParams params {};
    params.numQHeads        = 16;
    params.numKVHeads       = 2;
    params.headDim          = 256;
    params.maxSelected      = 2048;
    params.kvType           = compute::KvCacheType::Q4_0;
    const std::size_t waves = opencl::detail::sparseLocalWaves(params);
    ASSERT_EQ(waves, 8U);
    std::array<unsigned, 256> visits {};
    for (std::size_t group = 0; group < 2; ++group) {
        for (std::size_t wave = 0; wave < waves; ++wave) {
            const std::size_t head = group * waves + wave;
            ASSERT_EQ(head / 8, group);
            for (std::size_t split = 0; split < 16; ++split)
                ++visits.at(head * 16 + split);
        }
    }
    for (const unsigned count : visits)
        EXPECT_EQ(count, 1U);
    params.maxSelected = 2047;
    EXPECT_EQ(opencl::detail::sparseLocalWaves(params), 4U);
    params.maxSelected = 2051;
    EXPECT_EQ(opencl::detail::sparseLocalWaves(params), 8U);
    params.kvType = compute::KvCacheType::Q8_0;
    EXPECT_EQ(opencl::detail::sparseLocalWaves(params), 4U);
    params.kvType     = compute::KvCacheType::Q4_0;
    params.numKVHeads = 4;
    EXPECT_EQ(opencl::detail::sparseLocalWaves(params), 4U);
    params.numQHeads  = 2;
    params.numKVHeads = 1;
    EXPECT_EQ(opencl::detail::sparseLocalWaves(params), 2U);
}

/// @brief Check packed weight bounds and unique local writes for all tile heights.
/// @details OCL-005-25 preserves zero padding and eight ordered values per fragment (OpenCL C 1.2 section 6.12.7).
TEST(OpenCLTest, Q80PrefillFragmentLayout)
{
    for (unsigned int valid = 1; valid <= 64; ++valid) {
        std::array<std::array<unsigned int, 8>, 64> tile {};
        for (unsigned int lid = 0; lid < 128; ++lid) {
            const unsigned int part = lid % 8;
            const unsigned int slot = (lid / 8 + part) % 8;
            for (unsigned int row = lid / 8; row < 64; row += 16) {
                ASSERT_EQ(tile[row][slot], 0U);
                const unsigned int offset = (row * 2 + part / 4) * 34 + 2 + 8 * (part % 4);
                ASSERT_EQ(offset % 2, 0U);
                ASSERT_EQ(offset + 8 <= valid * 68, row < valid);
                ASSERT_EQ(row * 64 + part * 8 + 8 <= valid * 64, row < valid);
                tile[row][slot] = row < valid ? offset : 0U;
            }
        }
        for (unsigned int row = 0; row < 64; ++row) {
            for (unsigned int col = 0; col < 64; col += 8) {
                const unsigned int src      = (row % 16 + col / 8) % 8;
                const unsigned int original = (row * 2 + col / 32) * 34 + 2 + col % 32;
                EXPECT_EQ(tile[row][src], row < valid ? original : 0U);
            }
        }
    }
}

/// @brief Check that the embedded gfx1200 kernel uses matching fragment rotations.
/// @details OCL-005-25 requires both bounds checks before reading an incomplete tile.
TEST(OpenCLTest, Q80PrefillFragmentSource)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_matmat_wmma_q8_0(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    for (const auto token : { "(first + part) & 7u", "(lane16 + kk + hgrp) & 7u", "As[row][slot]", "Bs[row][slot]",
             "if (gt < batch)", "if (gr < rows)", "vload8(part,", "vload4(part & 3u,", "convert_half8(q) * d" })
        EXPECT_NE(kernel.find(token), std::string_view::npos) << token;
}

/// @brief Verify the tall projection shape and profile limits.
/// @details Exercise each boundary and the missing kernel fallback (OCL-003-23).
TEST(OpenCLTest, TallProjectionDispatch)
{
    for (const std::size_t rows : { 8192U, 12288U }) {
        EXPECT_TRUE(opencl::detail::useTallQ80(rows, 2048U, true));
        EXPECT_FALSE(opencl::detail::useTallQ80(rows, 2048U, false));
        EXPECT_FALSE(opencl::detail::useTallQ80(rows - 1U, 2048U, true));
        EXPECT_FALSE(opencl::detail::useTallQ80(rows + 1U, 2048U, true));
        EXPECT_FALSE(opencl::detail::useTallQ80(rows, 2016U, true));
        EXPECT_FALSE(opencl::detail::useTallQ80(rows, 2080U, true));
    }
    EXPECT_FALSE(opencl::detail::useTallQ80(2048U, 4096U, true));
    EXPECT_FALSE(opencl::detail::useTallQ80(260U, 2048U, true));
}

/// @brief Verify scale selection and input coverage for attention and recurrent projections.
/// @details Check the last workgroup and every four-lane permutation (OCL-003-23, OCL-005-01).
TEST(OpenCLTest, TallProjectionScales)
{
    constexpr std::string_view entry = "__kernel void herald_amd_gfx1200_tall_q8_0(";
    const auto sources               = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    for (const auto source : opencl::kernelSourcesForProfile("generic"))
        EXPECT_EQ(source.find(entry), std::string_view::npos);
    const auto start = sources.back().find(entry);
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    ASSERT_NE(kernel.find("herald_amd_gfx1200_q80_accumulate16(weights + row * 2176u, vec, lane, 4u)"),
        std::string_view::npos);
    std::array<std::array<unsigned int, 2048>, 2> visits {};
    for (unsigned int lid = 0; lid < 64; ++lid) {
        const unsigned int wave = lid / 32;
        const unsigned int lane = lid % 32;
        for (unsigned int i = 0; i < 16; ++i) {
            const unsigned int owner = (lid & ~3U) + (i % 4);
            ASSERT_EQ(owner / 32, wave);
            const unsigned int block  = (owner % 32) / 8 + 4 * (i - i % 4 + owner % 4);
            const unsigned int offset = 4 * (lane % 8);
            ASSERT_EQ(block * 32 + offset, lane * 4 + 128 * i);
            ASSERT_LE((64 * (8190 + wave) + block) * sizeof(gguf::BlockQ80) + 2 + offset + 4, 17825792U);
            ASSERT_LE((64 * (12286 + wave) + block) * sizeof(gguf::BlockQ80) + 2 + offset + 4, 26738688U);
            for (unsigned int j = 0; j < 4; ++j)
                ++visits[wave][block * 32 + offset + j];
        }
    }
    for (const auto& wave : visits)
        for (const auto count : wave)
            EXPECT_EQ(count, 1U);
}

/// @brief Verify scale broadcasts for both supported block strides.
/// @details Check the four selector bytes in iteration order (OCL-005-16).
TEST(OpenCLTest, SharedProjectionSelectors)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("static inline float herald_amd_gfx1200_q80_accumulate16(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    // OCL-005-16. Each pair consumes eight consecutive products, including the last quartet.
    ASSERT_NE(
        kernel.find("#pragma unroll 2\n    for (uint base = 0u; base < 16u; base += 4u)"), std::string_view::npos);
    constexpr std::array<std::string_view, 4> selectors { "0x00", "0x55", "0xaa", "0xff" };
    std::size_t cursor = 0;
    for (const auto selector : selectors) {
        cursor = kernel.find("__builtin_amdgcn_mov_dpp(bits, ", cursor);
        ASSERT_NE(cursor, std::string_view::npos);
        cursor += std::string_view("__builtin_amdgcn_mov_dpp(bits, ").size();
        ASSERT_TRUE(kernel.substr(cursor).starts_with(selector));
    }
}

/// @brief Verify the contiguous gate and its general fallback in the embedded profile.
/// @details `OCL-005-23` reuses the input after the ordered reduction before replacing it.
TEST(OpenCLTest, RecurrentGateReuse)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_head_rms_norm_sigmoid_mul(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel  = sources.back().substr(start, end - start);
    std::size_t cursor = 0;
    for (const auto marker : { "get_local_size(0) != 32u", "head_dim == 128u && gate_row_stride == 0u",
             "vload4(lane, src + base)", "vload4(lane, gate + base + gate_offset)", "vload4(lane, weight)",
             "herald_amd_gfx1200_sparse_sum(dot(activation, activation))", "vstore4(activation * inv * scale * sig",
             "return;", "gate_row_stride > 0u", "herald_amd_gfx1200_wave32_sum" }) {
        cursor = kernel.find(marker, cursor);
        ASSERT_NE(cursor, std::string_view::npos);
    }
}

/// @brief Check the in-place vector partition and final gate address.
/// @details `OCL-005-23` permits any scalar offset, including an offset between vector boundaries.
TEST(OpenCLTest, RecurrentGateBounds)
{
    for (const std::size_t offset : { 0U, 1U, 8192U }) {
        std::array<unsigned int, 4096> visits {};
        for (std::size_t head = 0; head < 32; ++head) {
            for (std::size_t lane = 0; lane < 32; ++lane) {
                const std::size_t first = head * 128 + lane * 4;
                ASSERT_LE(first + 4, visits.size());
                ASSERT_LE(offset + first + 4, offset + visits.size());
                ASSERT_LE(lane * 4 + 4, 128U);
                for (std::size_t i = first; i < first + 4; ++i)
                    ++visits[i];
            }
        }
        for (const auto count : visits)
            EXPECT_EQ(count, 1U);
    }
}

/// @brief Check launch selection and device index limits before binding buffers.
/// @details OCL-003-27 keeps both generic fallbacks and rejects truncated argument ranges.
TEST(OpenCLTest, DeltaPrepareLaunch)
{
    EXPECT_EQ(opencl::detail::deltaPrepareLocalSize(128, true), 32U);
    EXPECT_EQ(opencl::detail::deltaPrepareLocalSize(128, false), 64U);
    for (const auto width : { 64U, 127U, 129U, 256U })
        EXPECT_EQ(opencl::detail::deltaPrepareLocalSize(width, true), 64U);
    constexpr std::size_t limit = std::numeric_limits<opencl::ClUInt>::max();
    EXPECT_FALSE(opencl::detail::validDeltaPrepareExtent(std::nullopt, 0, 32));
    EXPECT_TRUE(opencl::detail::validDeltaPrepareExtent(8192, 32, 32));
    EXPECT_TRUE(opencl::detail::validDeltaPrepareExtent(limit, limit - 32, 32));
    EXPECT_FALSE(opencl::detail::validDeltaPrepareExtent(8192, limit - 31, 32));
    EXPECT_FALSE(opencl::detail::validDeltaPrepareExtent(8192, std::numeric_limits<std::size_t>::max(), 1));
    if constexpr (sizeof(std::size_t) > sizeof(opencl::ClUInt))
        EXPECT_FALSE(opencl::detail::validDeltaPrepareExtent(limit + 1U, 0, 1));
}

/// @brief Compare both reduction orders using nonuniform values.
/// @details OCL-005-22 preserves each ordered pair before the final five reduction levels.
TEST(OpenCLTest, DeltaPrepareOrder)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_deltanet_prepare(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    EXPECT_EQ(kernel.find("barrier("), std::string_view::npos);
    EXPECT_NE(kernel.find("get_local_size(0) != 32u"), std::string_view::npos);
    EXPECT_NE(kernel.find("herald_amd_gfx1200_mix_lane_zero(q0 + q1)"), std::string_view::npos);
    EXPECT_NE(kernel.find("herald_amd_gfx1200_mix_lane_zero(k0 + k1)"), std::string_view::npos);
    std::array<float, 128> input {};
    std::array<float, 64> generic {};
    std::array<float, 32> wave {};
    for (std::size_t i = 0; i < input.size(); ++i)
        input[i] = static_cast<float>((i * 71U) % 97U) / 31.0F;
    for (std::size_t i = 0; i < generic.size(); ++i)
        generic[i] = std::fma(input[i + 64], input[i + 64], input[i] * input[i]);
    for (std::size_t i = 0; i < wave.size(); ++i) {
        const float lower = std::fma(input[i + 64], input[i + 64], input[i] * input[i]);
        const float upper = std::fma(input[i + 96], input[i + 96], input[i + 32] * input[i + 32]);
        wave[i]           = lower + upper;
    }
    for (std::size_t stride = 32; stride > 0; stride /= 2) {
        for (std::size_t i = 0; i < stride; ++i) {
            generic[i] += generic[i + stride];
            if (stride < 32)
                wave[i] += wave[i ^ stride];
            EXPECT_EQ(generic[i], wave[i]);
        }
    }
}

/// @brief Check the embedded single-token DeltaNet specialisation.
/// @details OCL-005-21 requires one shared load barrier and three full-wave exchanges.
TEST(OpenCLTest, DeltaStepExchanges)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_gated_deltanet_step(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    const auto fence  = kernel.find("barrier(CLK_LOCAL_MEM_FENCE)");
    ASSERT_NE(fence, std::string_view::npos);
    EXPECT_EQ(kernel.find("barrier(", fence + 1U), std::string_view::npos);
    EXPECT_LT(kernel.find("get_local_size(0) != 256u"), fence);
    EXPECT_LT(kernel.find("head_dim != 128u"), fence);
    auto cursor = fence;
    for (const auto exchange : { "ds_bpermute(peer, as_int(pred_part))",
             "ds_bpermute((int)((lane & 15u) * sizeof(float)), as_int(err))", "ds_bpermute(peer, as_int(acc_part))" }) {
        cursor = kernel.find(exchange, cursor);
        ASSERT_NE(cursor, std::string_view::npos);
    }
}

/// @brief Check all state addresses and the two shared vector layouts.
/// @details OCL-005-21 keeps both partners in the same wave and writes each output once.
TEST(OpenCLTest, DeltaColumnOwnership)
{
    std::array<unsigned int, 16384> visits {};
    std::array<unsigned int, 128> outputs {};
    for (unsigned int lid = 0; lid < 256; ++lid) {
        const unsigned int lane   = lid & 31U;
        const unsigned int side   = lane >> 4;
        const unsigned int column = (lid >> 5) * 16U + (lane & 15U);
        const unsigned int peer   = lid ^ 16U;
        ASSERT_EQ(peer / 32, lid / 32);
        ASSERT_EQ((peer / 32) * 16 + peer % 16, column);
        ASSERT_EQ((peer / 16) % 2, 1U - side);
        ASSERT_LT(column, outputs.size());
        if (side == 0U)
            ++outputs[column];
        for (unsigned int i = 0; i < 64; ++i) {
            const unsigned int row  = side * 64 + i;
            const unsigned int slot = 2 * (row & 63U) + (row >> 6);
            ASSERT_EQ(slot, 2 * i + side);
            ASSERT_LT(slot, 128U);
            const unsigned int address = row * 128 + column;
            ASSERT_LT(address, visits.size());
            ++visits[address];
        }
    }
    for (const auto count : visits)
        EXPECT_EQ(count, 1U);
    for (const auto count : outputs)
        EXPECT_EQ(count, 1U);
}

/// @brief Check the specialised router schedule and the final permitted addresses.
/// @details OCL-005-20 keeps the vector order in every lane and uses the verified lane-zero tree.
TEST(OpenCLTest, RouterScoreOrder)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_matvec_f32(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    EXPECT_NE(kernel.find("rows == 256u && cols == 2048u"), std::string_view::npos);
    EXPECT_NE(kernel.find("weights + r * 512u"), std::string_view::npos);
    EXPECT_NE(kernel.find("#pragma unroll 4"), std::string_view::npos);
    EXPECT_NE(kernel.find("i < 16u"), std::string_view::npos);
    EXPECT_NE(kernel.find("l + 32u * i"), std::string_view::npos);
    EXPECT_NE(kernel.find("herald_amd_gfx1200_mix_lane_zero(acc)"), std::string_view::npos);
    EXPECT_NE(kernel.find("else if ((cols & 3u) == 0u)"), std::string_view::npos);
    std::array<unsigned int, 2048> visits {};
    for (unsigned int lane = 0; lane < 32; ++lane) {
        unsigned int original = lane;
        for (unsigned int i = 0; i < 16; ++i) {
            const unsigned int vector = lane + 32 * i;
            ASSERT_EQ(vector, original);
            ASSERT_LE((255 * 512 + vector + 1) * 4, 256 * 2048U);
            ASSERT_LE(4 * vector + 4, visits.size());
            for (unsigned int element = 0; element < 4; ++element)
                ++visits[4 * vector + element];
            original += 32;
        }
        EXPECT_GE(original, 512U);
    }
    for (const auto count : visits)
        EXPECT_EQ(count, 1U);
}

/// @brief Verify both lookup banks for every four-bit IQ4_XS expert weight.
/// @details OCL-005-19 keeps the GGUF table order for both nibbles of each byte.
TEST(OpenCLTest, ExpertIq4RegisterLookup)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("static inline float4 herald_amd_gfx1200_expert_iq4_values(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto helper = sources.back().substr(start, end - start);
    ASSERT_NE(helper.find("indices & 0x07070707u"), std::string_view::npos);
    ASSERT_NE(helper.find("0x03020100u | ((indices >> 1) & 0x04040404u)"), std::string_view::npos);
    ASSERT_NE(helper.find("__builtin_amdgcn_perm(upper, lower, bank)"), std::string_view::npos);
    const auto kernelStart = sources.back().find("__kernel void herald_amd_gfx1200_moe_fused_swiglu_iq4_xs(");
    ASSERT_NE(kernelStart, std::string_view::npos);
    const auto kernel = sources.back().substr(kernelStart, sources.back().find("\n}", kernelStart) - kernelStart);
    ASSERT_EQ(kernel.find("__local"), std::string_view::npos);
    ASSERT_EQ(kernel.find("barrier("), std::string_view::npos);
    for (unsigned int value = 0; value < 256; ++value) {
        const unsigned int word = (value * 0x01010101U) ^ 0x81f07800U;
        for (const unsigned int shift : { 0U, 4U }) {
            const unsigned int indices = word >> shift;
            const unsigned int pick    = indices & 0x07070707U;
            const unsigned int bank    = 0x03020100U | ((indices >> 1) & 0x04040404U);
            for (unsigned int pos = 0; pos < 4; ++pos) {
                const unsigned int selector = (bank >> (8 * pos)) & 255U;
                ASSERT_LT(selector, 8U);
                ASSERT_EQ(selector % 4, pos);
                const unsigned int index    = (selector / 4) * 8 + ((pick >> (8 * (selector % 4))) & 7U);
                const unsigned int expected = (word >> (8 * pos + shift)) & 15U;
                ASSERT_EQ(gguf::iq4NlValues[index], gguf::iq4NlValues[expected]);
            }
        }
    }
}

/// @brief Check both ordered Q8_0 scales for every stream in a four-lane group.
/// @details Exercise all Wave32 selectors and the last packed row under OCL-005-18.
TEST(OpenCLTest, HyperConnectionUpScales)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_hc_up_combine_q8_0(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    ASSERT_NE(kernel.find("lo_dim == 256u && hc_count == 4u"), std::string_view::npos);
    ASSERT_NE(kernel.find("base0 + (size_t)(lane & 3u) * stream_bytes"), std::string_view::npos);
    ASSERT_NE(kernel.find("owner + 4u * 34u"), std::string_view::npos);
    ASSERT_NE(kernel.find("vload_half2(0, (__private const half*)&scales[stream])"), std::string_view::npos);
    const std::array<std::string_view, 4> selectors { "0x00", "0x55", "0xaa", "0xff" };
    std::size_t cursor = 0;
    for (const auto selector : selectors) {
        cursor = kernel.find("__builtin_amdgcn_mov_dpp(bits, " + std::string(selector), cursor);
        ASSERT_NE(cursor, std::string_view::npos);
        ++cursor;
    }
    constexpr unsigned int hidden = 2048;
    for (unsigned int lane = 0; lane < 32; ++lane) {
        for (unsigned int stream = 0; stream < 4; ++stream) {
            const unsigned int control = 0x55U * stream;
            const unsigned int owner   = (lane & ~3U) | ((control >> (2 * (lane & 3U))) & 3U);
            ASSERT_EQ(owner / 8, lane / 8);
            for (unsigned int part = 0; part < 2; ++part) {
                const unsigned int block  = owner / 8 + 4 * part;
                const unsigned int row    = (owner % 4 + 1) * hidden - 1;
                const unsigned int column = 4 * lane + 128 * part;
                ASSERT_EQ(row * 8 + block, ((stream + 1) * hidden - 1) * 8 + column / 32);
                ASSERT_LE((row * 8 + block) * sizeof(gguf::BlockQ80) + 2 + column % 32 + 4, 2228224U);
                ASSERT_LE(column + 4, 256U);
            }
        }
    }
}

/// @brief Verify the four-wave projection against the original block schedule.
/// @details Exercise the final row and every input position for both hyper-connection projections (OCL-005-11,
/// OCL-005-16).
TEST(OpenCLTest, HyperConnectionSplitScales)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_matvec_q8_0_splitk(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    ASSERT_NE(kernel.find("rows == 260u && cols == 8192u"), std::string_view::npos);
    ASSERT_NE(kernel.find("herald_amd_gfx1200_q80_accumulate16(row_ptr, vec, lid, 16u)"), std::string_view::npos);
    std::array<unsigned int, 8192> visits {};
    for (unsigned int lid = 0; lid < 128; ++lid) {
        const unsigned int lane = lid % 32;
        const unsigned int wave = lid / 32;
        for (unsigned int i = 0; i < 16; ++i) {
            const unsigned int source = (lid & ~3U) + i % 4;
            const unsigned int block  = source / 8 + 16 * (i - i % 4 + source % 4);
            ASSERT_EQ(source / 32, wave);
            ASSERT_EQ(block, wave * 4 + lane / 8 + i * 16);
            const unsigned int offset = (lane % 8) * 4;
            const unsigned int input  = lid * 4 + i * 512;
            ASSERT_EQ(input, block * 32 + offset);
            ASSERT_LE((259 * 256 + block) * sizeof(gguf::BlockQ80) + 2 + offset + 4, 2263040U);
            ASSERT_LE(input + 4, visits.size());
            for (unsigned int j = 0; j < 4; ++j)
                ++visits[input + j];
        }
    }
    for (const auto count : visits)
        EXPECT_EQ(count, 1U);
}

/// @brief Verify coverage and last accesses for the paired output projection.
/// @details Check the exact launch and packed block bounds (`OCL-003-23`, `OCL-005-13`).
TEST(OpenCLTest, OutputProjectionLayout)
{
    const auto generic                = opencl::kernelSourcesForProfile("generic");
    const auto rdna                   = opencl::kernelSourcesForProfile("amd/gfx1200");
    constexpr std::string_view kernel = "__kernel void herald_amd_gfx1200_output_pair(";
    ASSERT_FALSE(rdna.empty());
    ASSERT_NE(rdna.back().find(kernel), std::string_view::npos);
    for (const auto source : generic)
        EXPECT_EQ(source.find(kernel), std::string_view::npos);

    constexpr std::size_t rows     = 2048;
    constexpr std::size_t cols     = 4096;
    constexpr std::size_t rowBytes = (cols / 32) * sizeof(gguf::BlockQ80);
    std::array<unsigned int, cols> visits {};
    for (std::size_t lane = 0; lane < 32; ++lane) {
        for (std::size_t i = 0; i < 32; ++i) {
            const std::size_t block  = (lane >> 3) + 4 * i;
            const std::size_t offset = (lane & 7U) * 4;
            const std::size_t input  = lane * 4 + 128 * i;
            ASSERT_EQ(input, block * 32 + offset);
            ASSERT_LE(input + 4, cols);
            ASSERT_LE(block * 34 + 2 + offset + 4, rowBytes);
            for (std::size_t j = 0; j < 4; ++j)
                ++visits[input + j];
        }
    }
    for (const auto count : visits)
        EXPECT_EQ(count, 1U);
    EXPECT_EQ(rows * rowBytes, 8912896U);
    EXPECT_EQ(1024U * 2U * sizeof(float), 8192U);
}

/// @brief Restrict the paired projection to complete output and vocabulary shapes.
/// @details OCL-003-23 keeps missing kernels, unsplit heads and adjacent shapes on their previous paths.
TEST(OpenCLTest, PairedProjectionDispatch)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_output_pair(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    EXPECT_TRUE(opencl::detail::usePairedQ80(2048U, 4096U, true));
    EXPECT_FALSE(opencl::detail::usePairedQ80(2048U, 4096U, false));
    for (const std::size_t rows : { 99328U, 124160U, 148992U }) {
        EXPECT_TRUE(opencl::detail::usePairedQ80(rows, 2048U, true));
        EXPECT_NE(kernel.find("rows == " + std::to_string(rows) + "u"), std::string_view::npos);
        EXPECT_FALSE(opencl::detail::usePairedQ80(rows, 2048U, false));
        EXPECT_FALSE(opencl::detail::useTallQ80(rows, 2048U, true));
        EXPECT_FALSE(opencl::detail::usePairedQ80(rows - 1U, 2048U, true));
        EXPECT_FALSE(opencl::detail::usePairedQ80(rows + 1U, 2048U, true));
        EXPECT_FALSE(opencl::detail::usePairedQ80(rows, 2016U, true));
        EXPECT_FALSE(opencl::detail::usePairedQ80(rows, 2080U, true));
        EXPECT_FALSE(opencl::detail::usePairedQ80(rows, 4096U, true));
    }
    for (const std::size_t rows : { 260U, 2048U, 8192U, 12288U, 248320U })
        EXPECT_FALSE(opencl::detail::usePairedQ80(rows, 2048U, true));
}

/// @brief Check the last row pair in each packed vocabulary partition.
/// @details OCL-005-13 requires exact input coverage and bounds for both weight rows and the two logits.
TEST(OpenCLTest, VocabularyProjectionLayout)
{
    constexpr std::size_t rowBytes = 64U * sizeof(gguf::BlockQ80);
    for (const std::size_t rows : { 99328U, 124160U, 148992U }) {
        const std::size_t weights = rows == 99328U ? 216137728U : (rows == 124160U ? 270172160U : 324206592U);
        const std::size_t logits  = rows == 99328U ? 397312U : (rows == 124160U ? 496640U : 595968U);
        const std::size_t pair    = rows / 2 - 1;
        ASSERT_EQ((2 * pair + 2) * rowBytes, weights);
        ASSERT_EQ((2 * pair + 2) * sizeof(float), logits);
        std::array<unsigned int, 2048> visits {};
        for (std::size_t lane = 0; lane < 32; ++lane) {
            for (std::size_t i = 0; i < 16; ++i) {
                const auto owner  = 4 * (lane / 4) + i % 4;
                const auto block  = owner / 8 + 4 * (i - i % 4 + owner % 4);
                const auto input  = lane * 4 + i * 128;
                const auto offset = (lane % 8) * 4;
                ASSERT_EQ(input, block * 32 + offset);
                ASSERT_LE(input + 4, visits.size());
                const auto first = 2 * pair * rowBytes + block * sizeof(gguf::BlockQ80);
                ASSERT_LE(first + 2 + offset + 4, (rows - 1) * rowBytes);
                ASSERT_LE(first + rowBytes + 2 + offset + 4, weights);
                for (std::size_t j = 0; j < 4; ++j)
                    ++visits[input + j];
            }
        }
        for (const auto count : visits)
            EXPECT_EQ(count, 1U);
    }
}

/// @brief Check both scale indices for every lane and iteration of the paired projection.
/// @details Compare each four-lane permutation with direct block indexing (OCL-005-13).
TEST(OpenCLTest, OutputScaleBroadcast)
{
    constexpr std::array<unsigned int, 4> controls { 0x00U, 0x55U, 0xaaU, 0xffU };
    constexpr std::array<std::string_view, 4> selectors { "0x00", "0x55", "0xaa", "0xff" };
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_output_pair(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel  = sources.back().substr(start, end - start);
    std::size_t cursor = 0;
    for (const auto selector : selectors) {
        cursor = kernel.find("__builtin_amdgcn_mov_dpp(bits, ", cursor);
        ASSERT_NE(cursor, std::string_view::npos);
        cursor += std::string_view("__builtin_amdgcn_mov_dpp(bits, ").size();
        ASSERT_TRUE(kernel.substr(cursor).starts_with(selector));
    }

    for (unsigned int lane = 0; lane < 32; ++lane) {
        for (unsigned int i = 0; i < 32; ++i) {
            const unsigned int source = (lane & ~3U) + ((controls[i % 4] >> (2 * (lane % 4))) & 3U);
            const unsigned int block  = source / 8 + 4 * (i - i % 4 + source % 4);
            ASSERT_EQ(block, lane / 8 + 4 * i);
            ASSERT_LT(block, 128U);
            const std::size_t first  = (2046U * 128U + block) * sizeof(gguf::BlockQ80);
            const std::size_t second = first + 128U * sizeof(gguf::BlockQ80);
            EXPECT_EQ(first % 2, 0U);
            EXPECT_EQ(second % 2, 0U);
            EXPECT_LE(second + 2, 8912896U);
        }
    }
}

/// @brief Check the ordered lane-zero reduction against the full wave butterfly.
/// @details Use unique leaf sequences to detect missing lanes or reordered additions (`OCL-005-11`).
TEST(OpenCLTest, HyperConnectionLaneZero)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("static inline float herald_amd_gfx1200_mix_lane_zero(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto helper = sources.back().substr(start, end - start);
    std::array<std::string, 32> reference {};
    for (std::size_t lane = 0; lane < reference.size(); ++lane)
        reference[lane] = static_cast<char>('A' + lane);
    auto shifted = reference;
    auto cursor  = helper.find("lane ^ 16u");
    ASSERT_NE(cursor, std::string_view::npos);
    ASSERT_NE(helper.find("return herald_amd_gfx1200_row_lane_zero(v)", cursor), std::string_view::npos);
    const auto row = sources.back().find("static inline float herald_amd_gfx1200_row_lane_zero(");
    ASSERT_NE(row, std::string_view::npos);
    const auto shifts = sources.back().substr(row, sources.back().find("\n}", row) - row);
    cursor            = 0;
    constexpr std::array<std::string_view, 4> controls { "0x108", "0x104", "0x102", "0x101" };
    for (std::size_t step = 16; step != 0; step >>= 1) {
        if (step < 16) {
            const auto control = controls[3U - std::countr_zero(step)];
            cursor             = shifts.find(control, cursor);
            ASSERT_NE(cursor, std::string_view::npos);
        }
        const auto old      = reference;
        const auto previous = shifted;
        for (std::size_t lane = 0; lane < reference.size(); ++lane) {
            reference[lane] += old[lane ^ step];
            if (step == 16)
                shifted[lane] += previous[lane ^ step];
            else if ((lane % 16) + step < 16)
                shifted[lane] += previous[lane + step];
            if (lane < step)
                ASSERT_EQ(shifted[lane], reference[lane]);
        }
    }
    EXPECT_EQ(shifted.front().size(), 32U);
}

/// @brief Verify both independent expert sums and the final partial group.
/// @details `OCL-005-24` requires the same ordered operands at lanes zero and sixteen.
TEST(OpenCLTest, ExpertRowSums)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto start = sources.back().find("__kernel void herald_amd_gfx1200_moe_matvec_q5_k_smallk(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = sources.back().find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto kernel = sources.back().substr(start, end - start);
    auto cursor       = kernel.find("herald_amd_gfx1200_row_lane_zero(acc0)");
    ASSERT_NE(cursor, std::string_view::npos);
    for (const auto marker :
        { "if (l16 == 0u)", "if (has_r1)", "herald_amd_gfx1200_row_lane_zero(acc1)", "if (l16 == 0u)" }) {
        cursor = kernel.find(marker, cursor);
        ASSERT_NE(cursor, std::string_view::npos);
    }
    std::array<std::string, 32> reference {};
    for (std::size_t lane = 0; lane < reference.size(); ++lane)
        reference[lane] = static_cast<char>('A' + lane);
    auto shifted = reference;
    for (std::size_t step = 8; step > 0; step >>= 1) {
        const auto old      = reference;
        const auto previous = shifted;
        for (std::size_t lane = 0; lane < reference.size(); ++lane) {
            reference[lane] += old[lane ^ step];
            if ((lane % 16) + step < 16)
                shifted[lane] += previous[lane + step];
            if ((lane % 16) < step)
                ASSERT_EQ(shifted[lane], reference[lane]);
        }
    }
    EXPECT_EQ(shifted[0].size(), 16U);
    EXPECT_EQ(shifted[16].size(), 16U);
}

/// @brief Check every bit of the packed expert header against the GGUF decoders.
/// @details OCL-005-17. A zero weight isolates the minimum. A unit weight also exposes the scale.
TEST(OpenCLTest, ExpertScalePairs)
{
    gguf::BlockQ4K four {};
    gguf::BlockQ5K five {};
    four.d    = gguf::float32ToFp16(1.0F);
    four.dmin = four.d;
    five.d    = four.d;
    five.dmin = four.d;
    for (std::size_t index = 1; index < 128; index += 32) {
        four.qs[index] = 0x11U;
        five.qs[index] = 0x11U;
    }
    std::array<float, gguf::superBlockElements> decodedFour {};
    std::array<float, gguf::superBlockElements> decodedFive {};
    for (std::size_t bit = 0; bit < 96; ++bit) {
        for (const std::uint32_t fill : { 0U, 0xffffffffU }) {
            std::array<std::uint32_t, 3> words { fill, fill, fill };
            words[bit / 32] ^= 1U << (bit % 32);
            std::memcpy(four.scales, words.data(), sizeof(four.scales));
            std::memcpy(five.scales, words.data(), sizeof(five.scales));
            gguf::dequantizeQ4K(four, decodedFour);
            gguf::dequantizeQ5K(five, decodedFive);
            for (std::size_t chunk = 0; chunk < 4; ++chunk) {
                const auto shift  = (chunk % 2) * 16;
                const auto pair   = ((words[0] >> shift) & 0xffffU) | ((words[1] >> shift) << 16);
                const auto tail   = words[2] >> shift;
                const auto low    = (tail & 0x0f0fU) | ((tail & 0xf0f0U) << 12);
                const auto upper  = (pair >> 2) & 0x30303030U;
                const auto packed = chunk < 2 ? pair & 0x3f3f3f3fU : low | upper;
                for (std::size_t side = 0; side < 2; ++side) {
                    const auto index   = chunk * 64 + side * 32;
                    const auto scale   = static_cast<float>((packed >> (8 * side)) & 255U);
                    const auto minimum = static_cast<float>((packed >> (16 + 8 * side)) & 255U);
                    ASSERT_EQ(decodedFour[index], -minimum);
                    ASSERT_EQ(decodedFour[index + 1], scale - minimum);
                    ASSERT_EQ(decodedFive[index], -minimum);
                    ASSERT_EQ(decodedFive[index + 1], scale - minimum);
                }
            }
        }
    }
}

/// @brief Check the embedded expert paths without a device.
/// @details OCL-005-17 requires both rows to decode packed fields. OCL-005-11 restricts the fused sums to lane zero.
TEST(OpenCLTest, ExpertScaleConsumers)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const auto source = sources.back();
    for (const std::string_view name : { "moe_fused_swiglu_q4_k", "moe_fused_swiglu_q5_k", "moe_matvec_q5_k_smallk" }) {
        const auto start = source.find("__kernel void herald_amd_gfx1200_" + std::string(name) + "(");
        ASSERT_NE(start, std::string_view::npos);
        const auto end = source.find("\n}", start);
        ASSERT_NE(end, std::string_view::npos);
        const auto kernel = source.substr(start, end - start);
        const auto first  = kernel.find("herald_amd_gfx1200_expert_scales(");
        ASSERT_NE(first, std::string_view::npos);
        EXPECT_NE(kernel.find("herald_amd_gfx1200_expert_scales(", first + 1), std::string_view::npos);
        EXPECT_EQ(kernel.find("unpack_k4_chunk("), std::string_view::npos);
        if (name.starts_with("moe_fused")) {
            EXPECT_NE(kernel.find("herald_amd_gfx1200_mix_lane_zero(acc_g)"), std::string_view::npos);
            EXPECT_NE(kernel.find("herald_amd_gfx1200_mix_lane_zero(acc_u)"), std::string_view::npos);
            EXPECT_NE(kernel.find("if (l == 0u)"), std::string_view::npos);
        }
    }
}

/// @brief Compare packed fifth bits with the GGUF decoder without an OpenCL device.
/// @details OCL-005-12 covers all eight sub-blocks and adjacent byte boundaries.
TEST(OpenCLTest, ExpertQ5PackedWeights)
{
    gguf::BlockQ5K block {};
    block.d = gguf::float32ToFp16(1.0F);
    for (std::size_t i = 0; i < 4; ++i) {
        block.scales[i]     = 1U;
        block.scales[i + 8] = 1U;
    }
    std::array<float, gguf::superBlockElements> decoded {};
    for (std::uint32_t pattern = 0; pattern < 256U; ++pattern) {
        for (std::size_t i = 0; i < 32; ++i)
            block.qh[i] = static_cast<std::uint8_t>(pattern ^ (i * 85U));
        for (std::size_t i = 0; i < 128; ++i)
            block.qs[i] = static_cast<std::uint8_t>((i * 37U + pattern) & 255U);
        gguf::dequantizeQ5K(block, decoded);
        for (std::size_t group = 0; group < 8; ++group) {
            for (std::size_t i = 0; i < 32; i += 4) {
                std::uint32_t low  = 0U;
                std::uint32_t high = 0U;
                std::memcpy(&low, &block.qs[(group / 2) * 32 + i], sizeof(low));
                std::memcpy(&high, &block.qh[i], sizeof(high));
                low >>= (group % 2) * 4;
                high >>= group;
                const std::uint32_t packed = (low & 0x0F0F0F0FU) | ((high & 0x01010101U) << 4);
                for (std::size_t j = 0; j < 4; ++j)
                    ASSERT_EQ(decoded[group * 32 + i + j], static_cast<float>((packed >> (8 * j)) & 255U));
            }
        }
    }
}

/// @brief Check the embedded single-write router contract without an OpenCL device.
/// @details OCL-005-03 keeps all temporary weights private until each rank owns its final pair.
TEST(OpenCLTest, RouterRankStores)
{
    const auto sources = opencl::kernelSourcesForProfile("amd/gfx1200");
    ASSERT_FALSE(sources.empty());
    const std::string_view source = sources.back();
    const auto start              = source.find("__kernel void herald_amd_gfx1200_moe_topk_router(");
    ASSERT_NE(start, std::string_view::npos);
    const auto end = source.find("\n}", start);
    ASSERT_NE(end, std::string_view::npos);
    const auto router = source.substr(start, end - start);
    const auto guard  = router.find("if (lane < top_k)");
    ASSERT_NE(guard, std::string_view::npos);
    for (const std::string_view output : { "id_out[", "w_out[" }) {
        const auto store = router.find(output);
        ASSERT_NE(store, std::string_view::npos);
        EXPECT_GT(store, guard);
        EXPECT_TRUE(router.substr(store + output.size()).starts_with("lane]"));
        EXPECT_EQ(router.rfind(output), store);
    }
}

/// @brief Check the embedded four-tap specialisation and fallback.
/// @details `OCL-002-19` preserves channel bounds, tap order and the oldest-first shift.
TEST(OpenCLTest, FourTapDecode)
{
    for (const auto profile : { "generic", "amd/gfx1200" }) {
        const auto sources = opencl::kernelSourcesForProfile(profile);
        ASSERT_GE(sources.size(), 4U);
        const std::string_view source = sources[3];
        const auto start              = source.find("__kernel void herald_causal_conv1d_silu(");
        ASSERT_NE(start, std::string_view::npos);
        const auto end = source.find("\n}", start);
        ASSERT_NE(end, std::string_view::npos);
        const auto kernel  = source.substr(start, end - start);
        std::size_t cursor = 0;
        for (const auto marker : { "c >= conv_dim", "kernel_size == 4u", "vload3(c, conv_state)", "vload4(c, weights)",
                 "history.x * taps.x", "history.y * taps.y", "history.z * taps.z", "x * taps.w",
                 "vstore3((float3)(history.y, history.z, x), c, conv_state)", "return;", "kernel_size - 1u" }) {
            cursor = kernel.find(marker, cursor);
            ASSERT_NE(cursor, std::string_view::npos);
        }
    }
}

/// @brief Check the three-sample window over consecutive tokens and adjacent channels.
/// @details `OCL-002-19` uses packed triples with no padding before the next channel.
TEST(OpenCLTest, FourTapHistory)
{
    constexpr std::size_t channels = 8192;
    std::vector<float> history(3 * channels, 0.0F);
    std::vector<float> expected(history);
    for (std::size_t token = 0; token < 6; ++token) {
        for (std::size_t channel = 0; channel < channels; ++channel) {
            const std::size_t base = 3 * channel;
            const float sample     = static_cast<float>(token * channels + channel + 1);
            const std::array<float, 3> next { history[base + 1], history[base + 2], sample };
            std::copy(next.begin(), next.end(), history.data() + base);
            for (std::size_t tap = 0; tap < 3; ++tap) {
                const std::size_t age = 2U - tap;
                if (token >= age)
                    expected[base + tap] = static_cast<float>((token - age) * channels + channel + 1);
            }
        }
        EXPECT_EQ(history, expected);
    }
}

TEST(OpenCLTest, OfflineLoaderAndKernelSource)
{
    testOfflineLoaderAndKernelSource();
}

TEST(OpenCLTest, LiveOracleParityGeneric)
{
    testLiveOracleParityIfAvailable(compute::KernelProfile::Generic);
}

TEST(OpenCLTest, LiveOracleParityGfx1200)
{
    testLiveOracleParityIfAvailable(compute::KernelProfile::Auto);
}

/// @brief Verifies element-wise floating-point parity between two vectors (`OCL-005-03`).
/// @param[in] got Candidate values.
/// @param[in] ref Reference values.
/// @param[in] label Diagnostic label on failure.
/// @param[in] tol Maximum allowed error.
/// @throws None (aborts via gtest assertions on failure).
void checkWave2Parity(const std::vector<float>& got, const std::vector<float>& ref, const char* label, float tol)
{
    ASSERT_EQ(got.size(), ref.size()) << label;
    for (std::size_t i = 0U; i < ref.size(); ++i)
        EXPECT_TRUE(approx(got[i], ref[i], tol)) << label << " idx=" << i << " got=" << got[i] << " ref=" << ref[i];
}

/// @brief Checks `hcUpCombine` with `activateLoInPlace = true` against the unfused path (`OCL-005-03`).
/// @param[in,out] cpu Reference CPU backend.
/// @param[in,out] gpu Live OpenCL backend.
/// @throws None (aborts via gtest assertions on failure).
void checkHcUpCombineInPlace(compute::CpuBackend& cpu, opencl::OpenCLBackend& gpu)
{
    constexpr std::size_t hc     = 4U;
    constexpr std::size_t h      = 19U;
    constexpr std::size_t loDim  = 16U;
    constexpr std::size_t stride = loDim + hc;
    std::vector<float> resHc(hc * h, 0.0F);
    std::vector<float> loRaw(stride, 0.0F);
    std::vector<std::uint16_t> upF16(hc * h * loDim, 0U);
    for (std::size_t i = 0U; i < resHc.size(); ++i)
        resHc[i] = 0.25F * static_cast<float>(static_cast<int>(i % 11U) - 5);
    for (std::size_t i = 0U; i < loRaw.size(); ++i)
        loRaw[i] = 0.2F * static_cast<float>(static_cast<int>(i % 9U) - 4);
    for (std::size_t i = 0U; i < upF16.size(); ++i)
        upF16[i] = gguf::float32ToFp16(0.125F * static_cast<float>(static_cast<int>(i % 7U) - 3));
    const compute::BufferId cRes = uploadFloats(cpu, resHc);
    const compute::BufferId cLoR = uploadFloats(cpu, loRaw);
    const compute::BufferId cLoI = uploadFloats(cpu, loRaw);
    const compute::BufferId cW   = *cpu.allocate(upF16.size() * sizeof(std::uint16_t));
    const compute::BufferId cRef = *cpu.allocate(h * sizeof(float));
    const compute::BufferId cFus = *cpu.allocate(h * sizeof(float));
    ASSERT_TRUE(cpu.upload(cW, std::as_bytes(std::span<const std::uint16_t>(upF16))).has_value());
    ASSERT_TRUE(cpu.hcActivateLo(cLoR, loDim, hc, 1U).has_value());
    ASSERT_TRUE(cpu.hcUpCombine({ cRef, cRes, cW, cLoR, hc, h, loDim, stride, 1U, false }).has_value());
    ASSERT_TRUE(cpu.hcUpCombine({ cFus, cRes, cW, cLoI, hc, h, loDim, stride, 1U, true }).has_value());
    const std::vector<float> cpuRef = downloadFloats(cpu, cRef, h);
    checkWave2Parity(downloadFloats(cpu, cFus, h), cpuRef, "cpu hcUpCombine activateLoInPlace", 1e-4F);
    const std::vector<float> cLoRef = downloadFloats(cpu, cLoR, stride);
    const std::vector<float> cLoFus = downloadFloats(cpu, cLoI, stride);
    for (std::size_t s = 0U; s < hc; ++s)
        EXPECT_TRUE(approx(cLoRef[loDim + s], cLoFus[loDim + s], 1e-5F));
    const compute::BufferId gRes = uploadFloats(gpu, resHc);
    const compute::BufferId gLoI = uploadFloats(gpu, loRaw);
    const compute::BufferId gW   = *gpu.allocate(upF16.size() * sizeof(std::uint16_t));
    const compute::BufferId gFus = *gpu.allocate(h * sizeof(float));
    ASSERT_TRUE(gpu.upload(gW, std::as_bytes(std::span<const std::uint16_t>(upF16))).has_value());
    ASSERT_TRUE(gpu.hcUpCombine({ gFus, gRes, gW, gLoI, hc, h, loDim, stride, 1U, true }).has_value());
    checkWave2Parity(downloadFloats(gpu, gFus, h), cpuRef, "gpu hcUpCombine activateLoInPlace", 2e-3F);
    const std::vector<float> gLoFus = downloadFloats(gpu, gLoI, stride);
    for (std::size_t s = 0U; s < hc; ++s)
        EXPECT_TRUE(approx(cLoRef[loDim + s], gLoFus[loDim + s], 1e-5F));
}

/// @brief Checks odd-row (`rows = 67`) `Q4_K`/`Q5_K` `matVec` and `IQ*` `moeFusedSwiGlu` parity (`OCL-005-01`,
/// `OCL-005-09`).
/// @param[in,out] cpu Reference CPU backend.
/// @param[in,out] gpu Live OpenCL backend.
/// @throws None (aborts via gtest assertions on failure).
void checkWave2OddRowParity(compute::CpuBackend& cpu, opencl::OpenCLBackend& gpu)
{
    constexpr std::size_t rows = 67U;
    constexpr std::size_t cols = 256U;
    std::vector<float> vec(cols, 0.0F);
    for (std::size_t i = 0U; i < cols; ++i)
        vec[i] = 0.2F * std::sin(static_cast<float>(i) * 0.11F);
    const compute::BufferId cX = uploadFloats(cpu, vec);
    const compute::BufferId gX = uploadFloats(gpu, vec);
    std::vector<gguf::BlockQ4K> w4(rows);
    std::vector<gguf::BlockQ5K> w5(rows);
    for (std::size_t r = 0U; r < rows; ++r) {
        w4[r].d    = gguf::float32ToFp16(0.0625F);
        w4[r].dmin = gguf::float32ToFp16(0.03125F);
        w5[r].d    = gguf::float32ToFp16(0.0625F);
        w5[r].dmin = gguf::float32ToFp16(0.03125F);
        for (std::size_t j = 0U; j < 12U; ++j) {
            w4[r].scales[j] = static_cast<std::uint8_t>((r + j) & 0x3FU);
            w5[r].scales[j] = static_cast<std::uint8_t>((r + j) & 0x3FU);
        }
        for (std::size_t j = 0U; j < 128U; ++j) {
            w4[r].qs[j] = static_cast<std::uint8_t>((r * 13U + j * 7U) & 0xFFU);
            w5[r].qs[j] = static_cast<std::uint8_t>((r * 11U + j * 5U) & 0xFFU);
        }
        for (std::size_t j = 0U; j < 32U; ++j)
            w5[r].qh[j] = static_cast<std::uint8_t>((r * 3U + j) & 0xFFU);
    }
    const compute::BufferId c4 = *cpu.allocate(w4.size() * sizeof(gguf::BlockQ4K));
    const compute::BufferId g4 = *gpu.allocate(w4.size() * sizeof(gguf::BlockQ4K));
    const compute::BufferId c5 = *cpu.allocate(w5.size() * sizeof(gguf::BlockQ5K));
    const compute::BufferId g5 = *gpu.allocate(w5.size() * sizeof(gguf::BlockQ5K));
    const compute::BufferId cO = *cpu.allocate(rows * sizeof(float));
    const compute::BufferId gO = *gpu.allocate(rows * sizeof(float));
    ASSERT_TRUE(cpu.upload(c4, std::as_bytes(std::span<const gguf::BlockQ4K>(w4))).has_value());
    ASSERT_TRUE(gpu.upload(g4, std::as_bytes(std::span<const gguf::BlockQ4K>(w4))).has_value());
    ASSERT_TRUE(cpu.upload(c5, std::as_bytes(std::span<const gguf::BlockQ5K>(w5))).has_value());
    ASSERT_TRUE(gpu.upload(g5, std::as_bytes(std::span<const gguf::BlockQ5K>(w5))).has_value());
    ASSERT_TRUE(cpu.matVecQ4K(cO, c4, cX, rows, cols).has_value() && gpu.matVecQ4K(gO, g4, gX, rows, cols).has_value());
    checkWave2Parity(downloadFloats(gpu, gO, rows), downloadFloats(cpu, cO, rows), "Q4_K 2-row odd-67 parity", 2e-3F);
    ASSERT_TRUE(cpu.matVecQ5K(cO, c5, cX, rows, cols).has_value() && gpu.matVecQ5K(gO, g5, gX, rows, cols).has_value());
    checkWave2Parity(downloadFloats(gpu, gO, rows), downloadFloats(cpu, cO, rows), "Q5_K 2-row odd-67 parity", 2e-3F);
}

TEST(OpenCLTest, Wave2HcAndOddRowParity)
{
    std::expected<std::unique_ptr<opencl::OpenCLBackend>, compute::ErrorCode> gpuRes
        = opencl::OpenCLBackend::create({});
    if (!gpuRes.has_value())
        return;
    compute::CpuBackend cpu;
    checkHcUpCombineInPlace(cpu, **gpuRes);
    checkWave2OddRowParity(cpu, **gpuRes);
}

TEST(OpenCLTest, MultiDeviceIfAvailable)
{
    testMultiDeviceIfAvailable();
}

TEST(OpenCLTest, RejectsRelativeLibraryPath)
{
    EXPECT_FALSE(opencl::Library::load("libOpenCL.so.1").has_value());
    EXPECT_FALSE(opencl::Library::load("/tmp/../libOpenCL.so.1").has_value());
}
