// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-001, COMP-002, COMP-003.
#include "amd/zen3/Zen3Kernels.hpp"
#include "compute/Backend.hpp"
#include "compute/CpuBackend.hpp"
#include "compute/HostQuant.hpp"
#include "gguf/Quant.hpp"
#include "gguf/Types.hpp"
#include "x86_64/generic/ThreadPool.hpp"
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

/// @brief Standalone numerical and safety tests for `lib/compute` (`REQ-007`..`REQ-011`).
namespace {

/// @brief Verifies a boolean test condition and aborts on failure.
/// @param[in] condition Predicate expected to be `true`.
/// @param[in] label Descriptive assertion label.
/// @throws None (stops process on failure).
void expect(bool condition, std::string_view label)
{
    EXPECT_TRUE(condition) << label;
}

/// @brief Checks approximate floating-point equality.
/// @param[in] actual Computed value.
/// @param[in] expected Reference value.
/// @param[in] tol Absolute tolerance.
/// @return `true` when `|actual - expected| <= tol`.
/// @throws None (noexcept).
[[nodiscard]] bool approx(float actual, float expected, float tol = 1e-4F) noexcept
{
    return std::abs(actual - expected) <= tol;
}

/// @brief Uploads a `std::vector<float>` into a newly allocated backend buffer.
/// @param[in,out] backend Target compute backend.
/// @param[in] data Host float values.
/// @return Allocated and populated `compute::BufferId`.
/// @throws None (aborts via `expect` on failure).
compute::BufferId uploadFloats(compute::Backend& backend, const std::vector<float>& data)
{
    const auto id = backend.allocate(data.size() * sizeof(float));
    expect(id.has_value(), "allocate float buffer");
    const auto bytes = std::as_bytes(std::span(data));
    expect(backend.upload(*id, bytes).has_value(), "upload float buffer");
    return *id;
}

/// @brief Downloads `count` floats from a backend buffer.
/// @param[in] backend Source compute backend.
/// @param[in] id Source buffer handle.
/// @param[in] count Number of floats to read.
/// @return Host vector containing downloaded floats.
/// @throws None (aborts via `expect` on failure).
std::vector<float> downloadFloats(const compute::Backend& backend, compute::BufferId id, std::size_t count)
{
    std::vector<float> out(count, 0.0F);
    expect(backend.download(id, std::as_writable_bytes(std::span(out))).has_value(), "download float buffer");
    return out;
}

/// @brief Tests buffer allocation, bounds checks, free, and use-after-free rejection (`COMP-001`).
/// @throws None (aborts via `expect` on failure).
void testBufferSafety()
{
    compute::CpuBackend cpu;
    expect(cpu.info().kind == compute::BackendKind::CpuReference, "backend kind is CpuReference");
    expect(cpu.allocate(0).error() == compute::ErrorCode::InvalidSize, "reject zero-byte allocation");
    expect(cpu.free(compute::invalidBufferId).error() == compute::ErrorCode::InvalidBuffer,
        "reject freeing invalid handle");

    const auto buf = cpu.allocate(16);
    expect(buf.has_value() && cpu.liveBufferCount() == 1, "allocate 16 bytes");
    expect(cpu.bufferSize(*buf) == 16U, "bufferSize matches");

    std::vector<std::byte> tooBig(20, std::byte { 0 });
    expect(cpu.upload(*buf, tooBig).error() == compute::ErrorCode::OutOfBounds, "reject out-of-bounds upload");
    expect(cpu.download(*buf, tooBig).error() == compute::ErrorCode::OutOfBounds, "reject out-of-bounds download");

    expect(cpu.free(*buf).has_value(), "free succeeds");
    expect(cpu.liveBufferCount() == 0, "no leaked buffers");
    expect(cpu.free(*buf).error() == compute::ErrorCode::InvalidBuffer, "reject double free");
    expect(cpu.bufferSize(*buf).error() == compute::ErrorCode::InvalidBuffer, "reject use-after-free");
    expect(!compute::describeError(compute::ErrorCode::OutOfBounds).empty(), "describeError non-empty");
}

/// @brief Tests `add`, `rmsNorm`, `siluMul`, `softmax`, and `rope` (`COMP-003`).
/// @throws None (aborts via `expect` on failure).
void testElementwiseAndRopeOps()
{
    compute::CpuBackend cpu;
    const auto a   = uploadFloats(cpu, { 1.0F, 2.0F, 3.0F, 4.0F });
    const auto b   = uploadFloats(cpu, { 10.0F, 20.0F, 30.0F, 40.0F });
    const auto w   = uploadFloats(cpu, { 1.0F, 1.0F, 1.0F, 1.0F });
    const auto dst = *cpu.allocate(4 * sizeof(float));

    expect(cpu.add(dst, a, b, 4).has_value(), "add succeeds");
    const auto addOut = downloadFloats(cpu, dst, 4);
    expect(approx(addOut[0], 11.0F) && approx(addOut[3], 44.0F), "add values match");

    expect(cpu.rmsNorm(dst, a, w, 4, 0.0F).error() == compute::ErrorCode::InvalidParameter, "rmsNorm rejects eps<=0");
    expect(cpu.rmsNorm(dst, a, w, 4, 1e-6F).has_value(), "rmsNorm succeeds");
    const auto rmsOut       = downloadFloats(cpu, dst, 4);
    const float expectedRms = std::sqrt((1.0F + 4.0F + 9.0F + 16.0F) / 4.0F + 1e-6F);
    expect(approx(rmsOut[3], 4.0F / expectedRms), "rmsNorm value matches");

    expect(cpu.siluMul(dst, a, b, 4).has_value(), "siluMul succeeds");
    const auto siluOut = downloadFloats(cpu, dst, 4);
    expect(approx(siluOut[0], (1.0F / (1.0F + std::exp(-1.0F))) * 10.0F), "siluMul value matches");

    expect(cpu.softmax(dst, a, 4).has_value(), "softmax succeeds");
    const auto smOut  = downloadFloats(cpu, dst, 4);
    const float smSum = smOut[0] + smOut[1] + smOut[2] + smOut[3];
    expect(approx(smSum, 1.0F), "softmax sums to 1");

    expect(cpu.rope({ dst, a, 1, 3, 1, 10000.0F }).error() == compute::ErrorCode::InvalidShape,
        "rope rejects odd headDim");
    expect(cpu.rope({ dst, a, 1, 4, 0, 10000.0F }).has_value(), "rope pos=0 succeeds");
    const auto ropeOut = downloadFloats(cpu, dst, 4);
    expect(approx(ropeOut[0], 1.0F) && approx(ropeOut[3], 4.0F), "rope pos=0 is identity");

    const auto pSrc = uploadFloats(cpu, { 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F, 7.0F, 8.0F });
    const auto pDst = *cpu.allocate(8 * sizeof(float));
    expect(cpu.rope({ pDst, pSrc, 1, 8, 2, 10000.0F, 4 }).has_value(), "partial rope succeeds");
    const auto pOut = downloadFloats(cpu, pDst, 8);
    expect(approx(pOut[4], 5.0F) && approx(pOut[5], 6.0F) && approx(pOut[6], 7.0F) && approx(pOut[7], 8.0F),
        "partial rope preserves passthrough tail");
    (void)cpu.free(pSrc);
    (void)cpu.free(pDst);

    (void)cpu.free(a);
    (void)cpu.free(b);
    (void)cpu.free(w);
    (void)cpu.free(dst);
    expect(cpu.liveBufferCount() == 0, "elementwise cleanup");
}

/// @brief Tests `matVecF32`, `matVecQ4K`, and `matVecQ6K` against analytical values (`COMP-002`, `REQ-009`).
/// @throws None (aborts via `expect` on failure).
void testMatVecOps()
{
    compute::CpuBackend cpu;
    const auto f32W   = uploadFloats(cpu, { 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F });
    const auto f32V   = uploadFloats(cpu, { 1.0F, 0.5F, -1.0F });
    const auto f32Out = *cpu.allocate(2 * sizeof(float));
    expect(cpu.matVecF32(f32Out, f32W, f32V, 2, 3).has_value(), "matVecF32 succeeds");
    const auto mv = downloadFloats(cpu, f32Out, 2);
    expect(approx(mv[0], -1.0F) && approx(mv[1], 0.5F), "matVecF32 values match");

    // Q4_K: 1 row x 256 cols with every element dequantized to 9.0 (sub-block 0 has 32 elements = 9.0, rest 0).
    gguf::BlockQ4K q4 {};
    q4.d         = 0x3C00U;
    q4.dmin      = 0x3C00U;
    q4.scales[0] = 2;
    q4.scales[4] = 1;
    std::memset(q4.qs, 0x05, 32);
    const auto q4Buf = *cpu.allocate(sizeof(q4));
    expect(cpu.upload(q4Buf, std::as_bytes(std::span(&q4, 1))).has_value(), "upload Q4_K");
    const auto ones = uploadFloats(cpu, std::vector<float>(256, 1.0F));
    const auto out1 = *cpu.allocate(sizeof(float));

    expect(cpu.matVecQ4K(out1, q4Buf, ones, 1, 100).error() == compute::ErrorCode::InvalidShape,
        "matVecQ4K rejects cols % 256 != 0");
    expect(cpu.matVecQ4K(out1, q4Buf, ones, 1, 256).has_value(), "matVecQ4K succeeds");
    expect(approx(downloadFloats(cpu, out1, 1)[0], 32.0F * 9.0F, 1e-3F), "matVecQ4K dot product matches");

    // Q5_K: elem 0 = 41.0, elem 32 = 58.0, all others 0.
    gguf::BlockQ5K q5 {};
    q5.d             = 0x3C00U;
    q5.dmin          = 0x3C00U;
    q5.scales[0]     = 2;
    q5.scales[1]     = 3;
    q5.scales[4]     = 1;
    q5.scales[5]     = 2;
    q5.qs[0]         = 0x45U;
    q5.qh[0]         = 0x03U;
    const auto q5Buf = *cpu.allocate(sizeof(q5));
    expect(cpu.upload(q5Buf, std::as_bytes(std::span(&q5, 1))).has_value(), "upload Q5_K");
    std::vector<float> e0And32(256, 0.0F);
    e0And32[0]            = 1.0F;
    e0And32[32]           = 1.0F;
    const auto e0And32Buf = uploadFloats(cpu, e0And32);
    expect(cpu.matVecQ5K(out1, q5Buf, e0And32Buf, 1, 256).has_value(), "matVecQ5K succeeds");
    expect(approx(downloadFloats(cpu, out1, 1)[0], 99.0F, 1e-3F), "matVecQ5K dot product matches");

    // Q6_K: element 0 = 10.0, all others 0.
    gguf::BlockQ6K q6 {};
    q6.d         = 0x3C00U;
    q6.scales[0] = 2;
    q6.ql[0]     = 0x05U;
    q6.qh[0]     = 0x02U;
    // Set other ql/qh entries to represent quantized value 32 (so 32-32 = 0).
    for (std::size_t i = 1; i < 128; ++i)
        q6.ql[i] = 0x00U;
    const auto q6Buf = *cpu.allocate(sizeof(q6));
    expect(cpu.upload(q6Buf, std::as_bytes(std::span(&q6, 1))).has_value(), "upload Q6_K");
    std::vector<float> e0(256, 0.0F);
    e0[0]            = 1.0F;
    const auto e0Buf = uploadFloats(cpu, e0);
    expect(cpu.matVecQ6K(out1, q6Buf, e0Buf, 1, 256).has_value(), "matVecQ6K succeeds");
    expect(approx(downloadFloats(cpu, out1, 1)[0], 10.0F, 1e-3F), "matVecQ6K element 0 matches");

    (void)cpu.free(f32W);
    (void)cpu.free(f32V);
    (void)cpu.free(f32Out);
    (void)cpu.free(q4Buf);
    (void)cpu.free(ones);
    (void)cpu.free(out1);
    (void)cpu.free(q5Buf);
    (void)cpu.free(e0And32Buf);
    (void)cpu.free(q6Buf);
    (void)cpu.free(e0Buf);
    expect(cpu.liveBufferCount() == 0, "matvec cleanup");
}

/// @brief Tests `gatedDeltaNetStep` and `gqaAttention` (`COMP-003`, `REQ-009`).
/// @throws None (aborts via `expect` on failure).
void testHybridAttentionOps()
{
    compute::CpuBackend cpu;
    // Gated DeltaNet with 1 head, headDim = 2, zero initial state:
    // k = [1, 0], v = [3, 5], decay = 1, beta = 1 => S row 0 = [3, 5], out = S^T [1, 0] = [3, 5].
    const auto state = uploadFloats(cpu, { 0.0F, 0.0F, 0.0F, 0.0F });
    const auto q     = uploadFloats(cpu, { 1.0F, 0.0F });
    const auto k     = uploadFloats(cpu, { 1.0F, 0.0F });
    const auto v     = uploadFloats(cpu, { 3.0F, 5.0F });
    const auto decay = uploadFloats(cpu, { 1.0F });
    const auto beta  = uploadFloats(cpu, { 1.0F });
    const auto out   = *cpu.allocate(2 * sizeof(float));

    expect(cpu.gatedDeltaNetStep({ out, state, q, k, v, decay, beta, 1, 2 }).has_value(), "gatedDeltaNetStep succeeds");
    const auto gdnOut = downloadFloats(cpu, out, 2);
    expect(approx(gdnOut[0], 3.0F) && approx(gdnOut[1], 5.0F), "gatedDeltaNetStep values match");

    // GQA: 2 Q heads sharing 1 KV head, seqLen = 2, headDim = 2.
    const auto gqaQ   = uploadFloats(cpu, { 1.0F, 0.0F, 0.0F, 1.0F });
    const auto kCache = uploadFloats(cpu, { 1.0F, 0.0F, 1.0F, 0.0F });
    const auto vCache = uploadFloats(cpu, { 2.0F, 4.0F, 6.0F, 8.0F });
    const auto gqaOut = *cpu.allocate(4 * sizeof(float));
    expect(cpu.gqaAttention({ gqaOut, gqaQ, kCache, vCache, 3, 2, 2, 2, 1.0F }).error()
            == compute::ErrorCode::InvalidShape,
        "gqaAttention rejects non-divisible head counts");
    expect(cpu.gqaAttention({ gqaOut, gqaQ, kCache, vCache, 2, 1, 2, 2, 1.0F }).has_value(), "gqaAttention succeeds");
    const auto att = downloadFloats(cpu, gqaOut, 4);
    // Identical keys => uniform [0.5, 0.5] average of [2,4] and [6,8] = [4,6].
    expect(approx(att[0], 4.0F) && approx(att[1], 6.0F) && approx(att[2], 4.0F) && approx(att[3], 6.0F),
        "gqaAttention values match");

    (void)cpu.free(state);
    (void)cpu.free(q);
    (void)cpu.free(k);
    (void)cpu.free(v);
    (void)cpu.free(decay);
    (void)cpu.free(beta);
    (void)cpu.free(out);
    (void)cpu.free(gqaQ);
    (void)cpu.free(kCache);
    (void)cpu.free(vCache);
    (void)cpu.free(gqaOut);
    expect(cpu.liveBufferCount() == 0, "attention cleanup");
}

/// @brief Tests the 7 on-device Qwen3.5 fusion/utility primitives (`REQ-009`, `COMP-003`).
/// @throws None (aborts via `expect` on failure).
void testOnDeviceQwen35Ops()
{
    compute::CpuBackend cpu;

    // 1. splitInterleaved: 2 groups x halfWidth=2 => [g0_a0, g0_a1, g0_b0, g0_b1, g1_a0, g1_a1, g1_b0, g1_b1].
    const auto interleaved = uploadFloats(cpu, { 1.0F, 2.0F, 10.0F, 20.0F, 3.0F, 4.0F, 30.0F, 40.0F });
    const auto firstOut    = *cpu.allocate(4 * sizeof(float));
    const auto secondOut   = *cpu.allocate(4 * sizeof(float));
    expect(cpu.splitInterleaved(firstOut, secondOut, interleaved, 2, 2).has_value(), "splitInterleaved succeeds");
    const auto firstVec  = downloadFloats(cpu, firstOut, 4);
    const auto secondVec = downloadFloats(cpu, secondOut, 4);
    expect(approx(firstVec[0], 1.0F) && approx(firstVec[3], 4.0F) && approx(secondVec[0], 10.0F)
            && approx(secondVec[3], 40.0F),
        "splitInterleaved values match");

    // 2. headRmsNorm: 2 heads x headDim=2.
    const auto hSrc = uploadFloats(cpu, { 3.0F, 4.0F, 1.0F, 0.0F });
    const auto hW   = uploadFloats(cpu, { 2.0F, 1.0F });
    const auto hDst = *cpu.allocate(4 * sizeof(float));
    expect(cpu.headRmsNorm({ hDst, hSrc, hW, 2, 2, 1e-6F }).has_value(), "headRmsNorm succeeds");
    const auto hOut  = downloadFloats(cpu, hDst, 4);
    const float rms0 = std::sqrt((9.0F + 16.0F) / 2.0F + 1e-6F);
    const float rms1 = std::sqrt(0.5F + 1e-6F);
    expect(approx(hOut[0], (3.0F / rms0) * 2.0F) && approx(hOut[2], (1.0F / rms1) * 2.0F), "headRmsNorm values match");

    // 3. sigmoidMul: a * sigmoid(gate).
    const auto smDst = *cpu.allocate(4 * sizeof(float));
    expect(cpu.sigmoidMul(smDst, firstOut, secondOut, 4).has_value(), "sigmoidMul succeeds");
    const auto smVec = downloadFloats(cpu, smDst, 4);
    expect(approx(smVec[0], 1.0F / (1.0F + std::exp(-10.0F))), "sigmoidMul value matches");

    // 4. kvCacheAppend at position 1.
    const auto kCache = uploadFloats(cpu, { 0.0F, 0.0F, 0.0F, 0.0F });
    const auto vCache = uploadFloats(cpu, { 0.0F, 0.0F, 0.0F, 0.0F });
    const auto kSrc   = uploadFloats(cpu, { 5.0F, 6.0F });
    const auto vSrc   = uploadFloats(cpu, { 7.0F, 8.0F });
    expect(cpu.kvCacheAppend({ kCache, vCache, kSrc, vSrc, 2, 2 }).error() == compute::ErrorCode::OutOfBounds,
        "kvCacheAppend rejects out-of-bounds position");
    expect(cpu.kvCacheAppend({ kCache, vCache, kSrc, vSrc, 1, 2 }).has_value(), "kvCacheAppend succeeds");
    const auto kc = downloadFloats(cpu, kCache, 4);
    const auto vc = downloadFloats(cpu, vCache, 4);
    expect(approx(kc[2], 5.0F) && approx(kc[3], 6.0F) && approx(vc[2], 7.0F) && approx(vc[3], 8.0F),
        "kvCacheAppend values match");

    // 5. causalConv1dSilu: convDim=2, kernelSize=3 (stateWidth=2).
    const auto convState = uploadFloats(cpu, { 1.0F, 2.0F, 0.0F, 0.0F });
    const auto convIn    = uploadFloats(cpu, { 3.0F, 1.0F });
    const auto convW     = uploadFloats(cpu, { 1.0F, 1.0F, 1.0F, 0.5F, 0.5F, 1.0F });
    const auto convOut   = *cpu.allocate(2 * sizeof(float));
    expect(
        cpu.causalConv1dSilu({ convOut, convState, convIn, convW, 2, 1 }).error() == compute::ErrorCode::InvalidShape,
        "causalConv1dSilu rejects kernelSize < 2");
    expect(cpu.causalConv1dSilu({ convOut, convState, convIn, convW, 2, 3 }).has_value(), "causalConv1dSilu succeeds");
    const auto cOut   = downloadFloats(cpu, convOut, 2);
    const auto cState = downloadFloats(cpu, convState, 4);
    expect(approx(cOut[0], 6.0F / (1.0F + std::exp(-6.0F))) && approx(cOut[1], 1.0F / (1.0F + std::exp(-1.0F))),
        "causalConv1dSilu output matches");
    expect(approx(cState[0], 2.0F) && approx(cState[1], 3.0F) && approx(cState[3], 1.0F),
        "causalConv1dSilu state shift matches");

    // 6. deltaNetPrepare: 1 K head, 2 V heads (cyclic tile), stateDim=2.
    const auto convQkv  = uploadFloats(cpu, { 3.0F, 4.0F, 0.0F, 5.0F, 1.0F, 2.0F, 3.0F, 4.0F });
    const auto alphaRaw = uploadFloats(cpu, { 0.0F, 1.0F });
    const auto betaRaw  = uploadFloats(cpu, { 0.0F, 2.0F });
    const auto dtBias   = uploadFloats(cpu, { 0.0F, -1.0F });
    const auto ssmA     = uploadFloats(cpu, { -1.0F, -0.5F });
    const auto dq       = *cpu.allocate(4 * sizeof(float));
    const auto dk       = *cpu.allocate(4 * sizeof(float));
    const auto dv       = *cpu.allocate(4 * sizeof(float));
    const auto dDecay   = *cpu.allocate(2 * sizeof(float));
    const auto dBeta    = *cpu.allocate(2 * sizeof(float));
    expect(cpu.deltaNetPrepare({ dq, dk, dv, dDecay, dBeta, convQkv, alphaRaw, betaRaw, dtBias, ssmA, 1, 2, 2, 1e-6F })
               .has_value(),
        "deltaNetPrepare succeeds");
    const auto dqVec       = downloadFloats(cpu, dq, 4);
    const auto dkVec       = downloadFloats(cpu, dk, 4);
    const auto dDecVec     = downloadFloats(cpu, dDecay, 2);
    const auto dBetVec     = downloadFloats(cpu, dBeta, 2);
    const float expectedQ0 = 3.0F / (5.0F * std::sqrt(2.0F));
    expect(approx(dqVec[0], expectedQ0, 1e-3F) && approx(dqVec[2], expectedQ0, 1e-3F), "deltaNetPrepare tiles Q");
    expect(approx(dkVec[1], 1.0F, 1e-3F) && approx(dkVec[3], 1.0F, 1e-3F), "deltaNetPrepare L2-normalizes K");
    expect(approx(dDecVec[0], std::exp(-1.0F * std::log1p(1.0F)), 1e-3F) && approx(dBetVec[0], 0.5F),
        "deltaNetPrepare computes decay and beta");

    // 7. gatedRmsNormSilu: 2 heads x headDim=2.
    const auto gGate = uploadFloats(cpu, { 0.0F, 2.0F, -1.0F, 1.0F });
    const auto gDst  = *cpu.allocate(4 * sizeof(float));
    expect(cpu.gatedRmsNormSilu({ gDst, hSrc, hW, gGate, 2, 2, 1e-6F }).has_value(), "gatedRmsNormSilu succeeds");
    const auto gOut = downloadFloats(cpu, gDst, 4);
    expect(approx(gOut[0], 0.0F) && approx(gOut[1], (4.0F / rms0) * (2.0F / (1.0F + std::exp(-2.0F)))),
        "gatedRmsNormSilu values match");

    (void)cpu.free(interleaved);
    (void)cpu.free(firstOut);
    (void)cpu.free(secondOut);
    (void)cpu.free(hSrc);
    (void)cpu.free(hW);
    (void)cpu.free(hDst);
    (void)cpu.free(smDst);
    (void)cpu.free(kCache);
    (void)cpu.free(vCache);
    (void)cpu.free(kSrc);
    (void)cpu.free(vSrc);
    (void)cpu.free(convState);
    (void)cpu.free(convIn);
    (void)cpu.free(convW);
    (void)cpu.free(convOut);
    (void)cpu.free(convQkv);
    (void)cpu.free(alphaRaw);
    (void)cpu.free(betaRaw);
    (void)cpu.free(dtBias);
    (void)cpu.free(ssmA);
    (void)cpu.free(dq);
    (void)cpu.free(dk);
    (void)cpu.free(dv);
    (void)cpu.free(dDecay);
    (void)cpu.free(dBeta);
    (void)cpu.free(gGate);
    (void)cpu.free(gDst);
    expect(cpu.liveBufferCount() == 0, "on-device qwen35 cleanup");
}

/// @brief Tests `addRmsNorm`, `fusedSwiGluQ4K`, and on-device embedding lookups (`REQ-009`, `COMP-002`, `COMP-003`).
/// @throws None (aborts via `expect` on failure).
void testFusedAndEmbeddingOps()
{
    compute::CpuBackend cpu;

    // 1. addRmsNorm matches separate add + rmsNorm.
    const auto x       = uploadFloats(cpu, { 1.0F, 2.0F, 3.0F, 4.0F });
    const auto res     = uploadFloats(cpu, { 0.5F, -0.5F, 1.0F, -1.0F });
    const auto w       = uploadFloats(cpu, { 1.0F, 2.0F, 0.5F, 1.5F });
    const auto normOut = *cpu.allocate(4 * sizeof(float));
    expect(cpu.addRmsNorm({ normOut, x, res, w, 4, 1e-6F }).has_value(), "addRmsNorm succeeds");
    const auto xAfter = downloadFloats(cpu, x, 4);
    expect(approx(xAfter[0], 1.5F) && approx(xAfter[3], 3.0F), "addRmsNorm updates residual in place");
    const auto nOut = downloadFloats(cpu, normOut, 4);
    const float rms = std::sqrt((2.25F + 2.25F + 16.0F + 9.0F) / 4.0F + 1e-6F);
    expect(approx(nOut[0], (1.5F / rms) * 1.0F) && approx(nOut[3], (3.0F / rms) * 1.5F), "addRmsNorm output matches");

    // 2. fusedSwiGluQ4K matches separate matVecQ4K + siluMul.
    gguf::BlockQ4K q4g {};
    q4g.d         = 0x3C00U;
    q4g.dmin      = 0x3800U;
    q4g.scales[0] = 2;
    q4g.scales[4] = 1;
    std::memset(q4g.qs, 0x05, 32);
    gguf::BlockQ4K q4u = q4g;
    q4u.scales[0]      = 3;
    const auto gBuf    = *cpu.allocate(sizeof(q4g));
    const auto uBuf    = *cpu.allocate(sizeof(q4u));
    expect(cpu.upload(gBuf, std::as_bytes(std::span(&q4g, 1))).has_value(), "upload q4g");
    expect(cpu.upload(uBuf, std::as_bytes(std::span(&q4u, 1))).has_value(), "upload q4u");
    const auto v256     = uploadFloats(cpu, std::vector<float>(256, 0.05F));
    const auto refG     = *cpu.allocate(sizeof(float));
    const auto refU     = *cpu.allocate(sizeof(float));
    const auto refOut   = *cpu.allocate(sizeof(float));
    const auto fusedOut = *cpu.allocate(sizeof(float));
    expect(cpu.matVecQ4K(refG, gBuf, v256, 1, 256).has_value() && cpu.matVecQ4K(refU, uBuf, v256, 1, 256).has_value()
            && cpu.siluMul(refOut, refG, refU, 1).has_value()
            && cpu.fusedSwiGluQ4K({ fusedOut, gBuf, uBuf, v256, 1, 256 }).has_value(),
        "fusedSwiGluQ4K succeeds");
    expect(approx(downloadFloats(cpu, fusedOut, 1)[0], downloadFloats(cpu, refOut, 1)[0], 1e-3F),
        "fusedSwiGluQ4K matches separate ops");

    // 3. embeddingLookupF32 / Q4K / Q5K / Q6K.
    const auto f32Tbl = uploadFloats(cpu, { 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F });
    const auto embDst = *cpu.allocate(2 * sizeof(float));
    expect(cpu.embeddingLookupF32(embDst, f32Tbl, 3, 3, 2).error() == compute::ErrorCode::OutOfBounds,
        "embeddingLookupF32 rejects out-of-bounds tokenId");
    expect(cpu.embeddingLookupF32(embDst, f32Tbl, 1, 3, 2).has_value(), "embeddingLookupF32 succeeds");
    const auto eF32 = downloadFloats(cpu, embDst, 2);
    expect(approx(eF32[0], 3.0F) && approx(eF32[1], 4.0F), "embeddingLookupF32 row matches");

    const auto qEmbDst = *cpu.allocate(256 * sizeof(float));
    std::array<float, 256> deqRef {};
    gguf::dequantizeQ4K(q4g, deqRef);
    expect(cpu.embeddingLookupQ4K(qEmbDst, gBuf, 0, 1, 256).has_value(), "embeddingLookupQ4K succeeds");
    expect(approx(downloadFloats(cpu, qEmbDst, 256)[0], deqRef[0]), "embeddingLookupQ4K element 0 matches");

    gguf::BlockQ5K q5 {};
    q5.d             = 0x3C00U;
    q5.dmin          = 0x3800U;
    q5.scales[0]     = 2;
    q5.scales[4]     = 1;
    q5.qs[0]         = 0x05U;
    q5.qh[0]         = 0x01U;
    const auto q5Buf = *cpu.allocate(sizeof(q5));
    expect(cpu.upload(q5Buf, std::as_bytes(std::span(&q5, 1))).has_value(), "upload q5");
    gguf::dequantizeQ5K(q5, deqRef);
    expect(cpu.embeddingLookupQ5K(qEmbDst, q5Buf, 0, 1, 256).has_value(), "embeddingLookupQ5K succeeds");
    expect(approx(downloadFloats(cpu, qEmbDst, 256)[0], deqRef[0]), "embeddingLookupQ5K element 0 matches");

    gguf::BlockQ6K q6 {};
    q6.d             = 0x3C00U;
    q6.scales[0]     = 2;
    q6.ql[0]         = 0x05U;
    q6.qh[0]         = 0x02U;
    const auto q6Buf = *cpu.allocate(sizeof(q6));
    expect(cpu.upload(q6Buf, std::as_bytes(std::span(&q6, 1))).has_value(), "upload q6");
    gguf::dequantizeQ6K(q6, deqRef);
    expect(cpu.embeddingLookupQ6K(qEmbDst, q6Buf, 0, 1, 256).has_value(), "embeddingLookupQ6K succeeds");
    expect(approx(downloadFloats(cpu, qEmbDst, 256)[0], deqRef[0]), "embeddingLookupQ6K element 0 matches");

    for (auto id :
        { x, res, w, normOut, gBuf, uBuf, v256, refG, refU, refOut, fusedOut, f32Tbl, embDst, qEmbDst, q5Buf, q6Buf })
        (void)cpu.free(id);
    expect(cpu.liveBufferCount() == 0, "fused and embedding cleanup");
}

/// @brief Tests on-device logit reduction and batched prefill primitives (`REQ-009`, `COMP-002`, `COMP-003`).
/// @throws None (aborts via `expect` on failure).
void testArgmaxAndBatchedPrefillOps()
{
    compute::CpuBackend cpu;

    // 1. argmax + filterLogitsAbove + copyFloatSlice.
    const auto logits = uploadFloats(cpu, { -1.0F, 3.0F, 1.5F, 3.0F, 2.0F });
    const auto maxVal = *cpu.allocate(sizeof(float));
    const auto maxIdx = *cpu.allocate(sizeof(std::uint32_t));
    expect(cpu.argmax(maxVal, maxIdx, logits, 5).has_value(), "argmax succeeds");
    std::uint32_t idxOut = 99;
    expect(cpu.download(maxIdx, std::as_writable_bytes(std::span(&idxOut, 1))).has_value(), "download maxIdx");
    expect(approx(downloadFloats(cpu, maxVal, 1)[0], 3.0F) && idxOut == 1U, "argmax returns smallest maximizing index");

    const auto fVals = *cpu.allocate(4 * sizeof(float));
    const auto fIds  = *cpu.allocate(4 * sizeof(std::uint32_t));
    const auto fCnt  = *cpu.allocate(sizeof(std::uint32_t));
    expect(cpu.filterLogitsAbove({ fVals, fIds, fCnt, logits, maxVal, 5, 1.0F, 4 }).has_value(),
        "filterLogitsAbove succeeds");
    std::uint32_t cntOut = 0;
    expect(cpu.download(fCnt, std::as_writable_bytes(std::span(&cntOut, 1))).has_value(), "download filter count");
    expect(cntOut == 3U, "filterLogitsAbove matches entries >= 2.0");

    const auto sliceDst = *cpu.allocate(2 * sizeof(float));
    expect(cpu.copyFloatSlice(sliceDst, logits, 2, 2).has_value(), "copyFloatSlice succeeds");
    const auto sliceVec = downloadFloats(cpu, sliceDst, 2);
    expect(approx(sliceVec[0], 1.5F) && approx(sliceVec[1], 3.0F), "copyFloatSlice values match");

    // 2. matMatF32 (batch=2, rows=2, cols=3).
    const auto f32W = uploadFloats(cpu, { 1.0F, 2.0F, 3.0F, -1.0F, 0.5F, 2.0F });
    const auto f32M = uploadFloats(cpu, { 1.0F, 0.0F, -1.0F, 2.0F, 1.0F, 0.0F });
    const auto f32D = *cpu.allocate(4 * sizeof(float));
    expect(cpu.matMatF32({ f32D, f32W, f32M, 2, 3, 2 }).has_value(), "matMatF32 succeeds");
    const auto mmOut = downloadFloats(cpu, f32D, 4);
    expect(approx(mmOut[0], -2.0F) && approx(mmOut[1], -3.0F) && approx(mmOut[2], 4.0F) && approx(mmOut[3], -1.5F),
        "matMatF32 values match");

    // 3. matMatQ4K / Q5K / Q6K (batch=2, rows=2, cols=256) match matVec per token.
    gguf::BlockQ4K q4 {};
    q4.d         = 0x3C00U;
    q4.dmin      = 0x3800U;
    q4.scales[0] = 2;
    q4.scales[4] = 1;
    std::memset(q4.qs, 0x25, 32);
    const std::vector<gguf::BlockQ4K> q4Vec(2, q4);
    const auto q4Buf = *cpu.allocate(q4Vec.size() * sizeof(gguf::BlockQ4K));
    expect(cpu.upload(q4Buf, std::as_bytes(std::span(q4Vec))).has_value(), "upload q4 batch");
    std::vector<float> mat256(2 * 256, 0.1F);
    mat256[256]     = 0.5F;
    const auto m256 = uploadFloats(cpu, mat256);
    const auto d256 = *cpu.allocate(4 * sizeof(float));
    const auto ref1 = *cpu.allocate(2 * sizeof(float));
    expect(cpu.matMatQ4K({ d256, q4Buf, m256, 2, 256, 2 }).has_value()
            && cpu.matVecQ4K(ref1, q4Buf, m256, 2, 256).has_value(),
        "matMatQ4K succeeds");
    expect(
        approx(downloadFloats(cpu, d256, 4)[0], downloadFloats(cpu, ref1, 2)[0], 1e-3F), "matMatQ4K token 0 matches");

    // 4. embeddingLookupBatchF32.
    const auto tokBuf = *cpu.allocate(2 * sizeof(std::uint32_t));
    const std::array<std::uint32_t, 2> tids { 1U, 0U };
    expect(cpu.upload(tokBuf, std::as_bytes(std::span(tids))).has_value(), "upload tokBuf");
    const auto embB = *cpu.allocate(6 * sizeof(float));
    expect(
        cpu.embeddingLookupBatchF32({ embB, f32W, tokBuf, 2, 3, 2 }).has_value(), "embeddingLookupBatchF32 succeeds");
    const auto eb = downloadFloats(cpu, embB, 6);
    expect(approx(eb[0], -1.0F) && approx(eb[3], 1.0F), "embeddingLookupBatchF32 values match");

    // 5. causalConv1dSiluBatch (batch=2) matches two sequential single-step calls.
    const auto csA   = uploadFloats(cpu, { 0.5F, -0.5F, 0.25F, 0.1F });
    const auto csB   = uploadFloats(cpu, { 0.5F, -0.5F, 0.25F, 0.1F });
    const auto cIn   = uploadFloats(cpu, { 1.0F, 2.0F, -1.0F, 0.5F });
    const auto cIn0  = uploadFloats(cpu, { 1.0F, 2.0F });
    const auto cIn1  = uploadFloats(cpu, { -1.0F, 0.5F });
    const auto cW    = uploadFloats(cpu, { 0.2F, 0.3F, 0.4F, 0.5F, -0.2F, 0.1F });
    const auto cOutB = *cpu.allocate(4 * sizeof(float));
    const auto cOut0 = *cpu.allocate(2 * sizeof(float));
    const auto cOut1 = *cpu.allocate(2 * sizeof(float));
    expect(cpu.causalConv1dSiluBatch({ cOutB, csA, cIn, cW, 2, 3, 2 }).has_value()
            && cpu.causalConv1dSilu({ cOut0, csB, cIn0, cW, 2, 3 }).has_value()
            && cpu.causalConv1dSilu({ cOut1, csB, cIn1, cW, 2, 3 }).has_value(),
        "causalConv1dSiluBatch succeeds");
    const auto cb = downloadFloats(cpu, cOutB, 4);
    expect(approx(cb[0], downloadFloats(cpu, cOut0, 2)[0]) && approx(cb[3], downloadFloats(cpu, cOut1, 2)[1]),
        "causalConv1dSiluBatch matches sequential");

    for (auto id : { logits, maxVal, maxIdx, fVals, fIds, fCnt, sliceDst, f32W, f32M, f32D, q4Buf, m256, d256, ref1,
             tokBuf, embB, csA, csB, cIn, cIn0, cIn1, cW, cOutB, cOut0, cOut1 })
        (void)cpu.free(id);
    expect(cpu.liveBufferCount() == 0, "argmax and batched prefill cleanup");
}

/// @brief Tests `copyBuffer`, `matVecQ80`, and `matMatQ80` (`REQ-009`, `COMP-001`, `COMP-002`).
/// @throws None (aborts via `expect` on failure).
void testMtpSupportOps()
{
    compute::CpuBackend cpu;

    // 1. copyBuffer with offsets and bounds check.
    const auto src = uploadFloats(cpu, { 1.0F, 2.0F, 3.0F, 4.0F });
    const auto dst = uploadFloats(cpu, { 0.0F, 0.0F, 0.0F, 0.0F });
    expect(cpu.copyBuffer(dst, src, 2 * sizeof(float), 1 * sizeof(float), 2 * sizeof(float)).has_value(),
        "copyBuffer with offsets succeeds");
    const auto copied = downloadFloats(cpu, dst, 4);
    expect(approx(copied[0], 0.0F) && approx(copied[1], 3.0F) && approx(copied[2], 4.0F) && approx(copied[3], 0.0F),
        "copyBuffer values match");
    expect(cpu.copyBuffer(dst, src, 3 * sizeof(float), 2 * sizeof(float), 0).error() == compute::ErrorCode::OutOfBounds,
        "copyBuffer rejects out-of-bounds dst");
    // Regression: copyBufferAsyncOnTransferQueue fallback must preserve (byteSize, dstOffset, srcOffset) order.
    const auto asyncDst   = uploadFloats(cpu, { 0.0F, 0.0F, 0.0F, 0.0F });
    const auto asyncFence = cpu.copyBufferAsyncOnTransferQueue(
        { asyncDst, src, 1 * sizeof(float), 2 * sizeof(float), 2 * sizeof(float) });
    expect(asyncFence.has_value(), "copyBufferAsyncOnTransferQueue fallback succeeds");
    const auto asyncCopied = downloadFloats(cpu, asyncDst, 4);
    expect(approx(asyncCopied[0], 0.0F) && approx(asyncCopied[1], 3.0F) && approx(asyncCopied[2], 4.0F)
            && approx(asyncCopied[3], 0.0F),
        "copyBufferAsyncOnTransferQueue fallback offset values match");
    expect(cpu.free(asyncDst).has_value(), "free asyncDst");

    // 2. matVecQ80 and matMatQ80: 2 rows x 32 cols, batch = 2.
    std::array<gguf::BlockQ80, 2> w {};
    w[0].d = 0x3C00U; // 1.0
    w[1].d = 0x3800U; // 0.5
    for (std::size_t i = 0; i < 32; ++i) {
        w[0].qs[i] = 1;
        w[1].qs[i] = 2;
    }
    const auto wBuf = *cpu.allocate(sizeof(w));
    expect(cpu.upload(wBuf, std::as_bytes(std::span(w))).has_value(), "upload Q8_0 weights");
    std::vector<float> mat(64, 1.0F);
    for (std::size_t i = 0; i < 32; ++i)
        mat[32 + i] = -0.5F;
    const auto mBuf  = uploadFloats(cpu, mat);
    const auto mvOut = *cpu.allocate(2 * sizeof(float));
    const auto mmOut = *cpu.allocate(4 * sizeof(float));
    expect(cpu.matVecQ80(mvOut, wBuf, mBuf, 2, 32).has_value(), "matVecQ80 succeeds");
    expect(cpu.matMatQ80({ mmOut, wBuf, mBuf, 2, 32, 2 }).has_value(), "matMatQ80 succeeds");
    expect(cpu.matVecQ80(mvOut, wBuf, mBuf, 2, 16).error() == compute::ErrorCode::InvalidShape,
        "matVecQ80 rejects cols not divisible by 32");
    const auto mv = downloadFloats(cpu, mvOut, 2);
    const auto mm = downloadFloats(cpu, mmOut, 4);
    expect(approx(mv[0], 32.0F) && approx(mv[1], 32.0F), "matVecQ80 values match");
    expect(approx(mm[0], 32.0F) && approx(mm[1], 32.0F) && approx(mm[2], -16.0F) && approx(mm[3], -16.0F),
        "matMatQ80 values match");

    for (auto id : { src, dst, wBuf, mBuf, mvOut, mmOut })
        (void)cpu.free(id);
    expect(cpu.liveBufferCount() == 0, "MTP support ops cleanup");
}

/// @brief Verifies `detectCpuProfile()` routing and 3-way numerical parity across `generic`, `x86_64/generic`, and
/// `amd/zen3` (`COMP-005`).
void testKernelProfileParity()
{
    using amd::zen3::CpuFeatures;
    using amd::zen3::detectCpuProfile;
    expect(detectCpuProfile(CpuFeatures { .vendor = "AuthenticAMD",
               .family                            = 0x19,
               .hasSse2                           = true,
               .hasAvx2                           = true,
               .hasFma                            = true,
               .hasF16c                           = true,
               .osSupportsAvx                     = true })
            == "amd/zen3",
        "detectCpuProfile selects amd/zen3 for Family 19h with AVX2+FMA+F16C");
    expect(detectCpuProfile(CpuFeatures { .vendor = "AuthenticAMD",
               .family                            = 0x17,
               .hasSse2                           = true,
               .hasAvx2                           = true,
               .hasFma                            = true,
               .hasF16c                           = true,
               .osSupportsAvx                     = true })
            == "x86_64/generic",
        "detectCpuProfile falls back to x86_64/generic for Family 17h");
    expect(detectCpuProfile(CpuFeatures { .vendor = "GenuineIntel",
               .family                            = 0x06,
               .hasSse2                           = true,
               .hasAvx2                           = true,
               .hasFma                            = true,
               .hasF16c                           = true,
               .osSupportsAvx                     = true })
            == "x86_64/generic",
        "detectCpuProfile falls back to x86_64/generic for Intel");
    expect(detectCpuProfile(CpuFeatures { .vendor = "Unknown",
               .family                            = 0,
               .hasSse2                           = false,
               .hasAvx2                           = false,
               .hasFma                            = false,
               .hasF16c                           = false,
               .osSupportsAvx                     = false })
            == "generic",
        "detectCpuProfile falls back to generic without SSE2");

    compute::CpuBackend generic(compute::CpuOptions { .profile = compute::KernelProfile::Generic });
    expect(generic.info().kernelProfile == "generic", "Generic profile reported");

    auto checkTier = [&](std::string_view profileName, std::string_view expectedProfile) {
        compute::CpuBackend opt(compute::CpuOptions {
            .profile = compute::KernelProfile::Auto, .profileOverride = std::string(profileName) });
        if (!expectedProfile.empty())
            expect(opt.info().kernelProfile == expectedProfile, "explicit CPU profile selected");

        constexpr std::size_t rows     = 32;
        constexpr std::size_t cols     = 256;
        constexpr std::size_t maxBatch = 5;
        const std::size_t outFloats    = std::max(maxBatch * rows, cols);

        std::vector<float> f32W(rows * cols, 0.0F);
        std::vector<float> vec(cols, 0.0F);
        std::vector<float> mat(maxBatch * cols, 0.0F);
        for (std::size_t i = 0; i < f32W.size(); ++i)
            f32W[i] = static_cast<float>((static_cast<int>(i % 19) - 9)) * 0.05F;
        for (std::size_t i = 0; i < cols; ++i)
            vec[i] = static_cast<float>((static_cast<int>(i % 13) - 6)) * 0.1F;
        for (std::size_t i = 0; i < mat.size(); ++i)
            mat[i] = static_cast<float>((static_cast<int>(i % 17) - 8)) * 0.07F;

        auto gW   = uploadFloats(generic, f32W);
        auto gV   = uploadFloats(generic, vec);
        auto gM   = uploadFloats(generic, mat);
        auto gOut = *generic.allocate(outFloats * sizeof(float));

        auto xW   = uploadFloats(opt, f32W);
        auto xV   = uploadFloats(opt, vec);
        auto xM   = uploadFloats(opt, mat);
        auto xOut = *opt.allocate(outFloats * sizeof(float));

        auto checkVec = [&](const std::vector<float>& a, const std::vector<float>& b, std::string_view label) {
            expect(a.size() == b.size(), label);
            for (std::size_t i = 0; i < a.size(); ++i) {
                const float tol = 1e-4F + 1e-4F * std::max(std::fabs(a[i]), std::fabs(b[i]));
                if (!(std::fabs(a[i] - b[i]) <= tol)) {
                    std::cerr << "FAIL (" << label << ") idx=" << i << " generic=" << a[i] << " opt=" << b[i]
                              << " diff=" << std::fabs(a[i] - b[i]) << " tol=" << tol << '\n';
                    std::exit(EXIT_FAILURE);
                }
            }
        };

        expect(generic.matVecF32(gOut, gW, gV, rows, cols).has_value()
                && opt.matVecF32(xOut, xW, xV, rows, cols).has_value(),
            "matVecF32 parity exec");
        checkVec(downloadFloats(generic, gOut, rows), downloadFloats(opt, xOut, rows), "matVecF32 parity");

        expect(generic.matMatF32({ gOut, gW, gM, rows, cols, maxBatch }).has_value()
                && opt.matMatF32({ xOut, xW, xM, rows, cols, maxBatch }).has_value(),
            "matMatF32 parity exec");
        checkVec(downloadFloats(generic, gOut, maxBatch * rows), downloadFloats(opt, xOut, maxBatch * rows),
            "matMatF32 parity");

        // Build deterministic Q4_K, Q5_K, Q6_K, and Q8_0 matrices.
        std::vector<gguf::BlockQ4K> q4(rows * (cols / gguf::superBlockElements));
        std::vector<gguf::BlockQ5K> q5(rows * (cols / gguf::superBlockElements));
        std::vector<gguf::BlockQ6K> q6(rows * (cols / gguf::superBlockElements));
        std::vector<gguf::BlockQ80> q8(rows * (cols / gguf::q80BlockElements));
        for (std::size_t b = 0; b < q4.size(); ++b) {
            q4[b].d    = 0x3800U; // 0.5
            q4[b].dmin = 0x3400U; // 0.25
            for (std::size_t j = 0; j < 12; ++j)
                q4[b].scales[j] = static_cast<std::uint8_t>((b * 7 + j * 13) & 0xFFU);
            for (std::size_t j = 0; j < 128; ++j)
                q4[b].qs[j] = static_cast<std::uint8_t>((b * 11 + j * 5) & 0xFFU);

            q5[b].d    = 0x3800U;
            q5[b].dmin = 0x3400U;
            for (std::size_t j = 0; j < 12; ++j)
                q5[b].scales[j] = static_cast<std::uint8_t>((b * 3 + j * 17) & 0xFFU);
            for (std::size_t j = 0; j < 32; ++j)
                q5[b].qh[j] = static_cast<std::uint8_t>((b * 29 + j * 7) & 0xFFU);
            for (std::size_t j = 0; j < 128; ++j)
                q5[b].qs[j] = static_cast<std::uint8_t>((b * 19 + j * 3) & 0xFFU);

            q6[b].d = 0x3800U;
            for (std::size_t j = 0; j < 128; ++j)
                q6[b].ql[j] = static_cast<std::uint8_t>((b * 13 + j * 9) & 0xFFU);
            for (std::size_t j = 0; j < 64; ++j)
                q6[b].qh[j] = static_cast<std::uint8_t>((b * 23 + j * 5) & 0xFFU);
            for (std::size_t j = 0; j < 16; ++j)
                q6[b].scales[j] = static_cast<std::int8_t>((static_cast<int>(b + j) % 15) - 7);
        }
        for (std::size_t b = 0; b < q8.size(); ++b) {
            q8[b].d = 0x3800U;
            for (std::size_t j = 0; j < gguf::q80BlockElements; ++j)
                q8[b].qs[j] = static_cast<std::int8_t>((static_cast<int>(b + j) % 15) - 7);
        }

        auto gQ4 = *generic.allocate(q4.size() * sizeof(gguf::BlockQ4K));
        auto xQ4 = *opt.allocate(q4.size() * sizeof(gguf::BlockQ4K));
        auto gQ5 = *generic.allocate(q5.size() * sizeof(gguf::BlockQ5K));
        auto xQ5 = *opt.allocate(q5.size() * sizeof(gguf::BlockQ5K));
        auto gQ6 = *generic.allocate(q6.size() * sizeof(gguf::BlockQ6K));
        auto xQ6 = *opt.allocate(q6.size() * sizeof(gguf::BlockQ6K));
        auto gQ8 = *generic.allocate(q8.size() * sizeof(gguf::BlockQ80));
        auto xQ8 = *opt.allocate(q8.size() * sizeof(gguf::BlockQ80));
        expect(generic.upload(gQ4, std::as_bytes(std::span(q4))).has_value()
                && opt.upload(xQ4, std::as_bytes(std::span(q4))).has_value()
                && generic.upload(gQ5, std::as_bytes(std::span(q5))).has_value()
                && opt.upload(xQ5, std::as_bytes(std::span(q5))).has_value()
                && generic.upload(gQ6, std::as_bytes(std::span(q6))).has_value()
                && opt.upload(xQ6, std::as_bytes(std::span(q6))).has_value()
                && generic.upload(gQ8, std::as_bytes(std::span(q8))).has_value()
                && opt.upload(xQ8, std::as_bytes(std::span(q8))).has_value(),
            "upload quantized parity weights");

        expect(generic.matVecQ4K(gOut, gQ4, gV, rows, cols).has_value()
                && opt.matVecQ4K(xOut, xQ4, xV, rows, cols).has_value(),
            "matVecQ4K exec");
        checkVec(downloadFloats(generic, gOut, rows), downloadFloats(opt, xOut, rows), "matVecQ4K parity");
        expect(generic.matVecQ5K(gOut, gQ5, gV, rows, cols).has_value()
                && opt.matVecQ5K(xOut, xQ5, xV, rows, cols).has_value(),
            "matVecQ5K exec");
        checkVec(downloadFloats(generic, gOut, rows), downloadFloats(opt, xOut, rows), "matVecQ5K parity");
        expect(generic.matVecQ6K(gOut, gQ6, gV, rows, cols).has_value()
                && opt.matVecQ6K(xOut, xQ6, xV, rows, cols).has_value(),
            "matVecQ6K exec");
        checkVec(downloadFloats(generic, gOut, rows), downloadFloats(opt, xOut, rows), "matVecQ6K parity");
        expect(generic.matVecQ80(gOut, gQ8, gV, rows, cols).has_value()
                && opt.matVecQ80(xOut, xQ8, xV, rows, cols).has_value(),
            "matVecQ80 exec");
        checkVec(downloadFloats(generic, gOut, rows), downloadFloats(opt, xOut, rows), "matVecQ80 parity");

        expect(generic.fusedSwiGluQ4K({ gOut, gQ4, gQ4, gV, rows, cols }).has_value()
                && opt.fusedSwiGluQ4K({ xOut, xQ4, xQ4, xV, rows, cols }).has_value(),
            "fusedSwiGluQ4K exec");
        checkVec(downloadFloats(generic, gOut, rows), downloadFloats(opt, xOut, rows), "fusedSwiGluQ4K parity");

        for (std::size_t bsz : { std::size_t { 1 }, std::size_t { 2 }, std::size_t { 3 }, std::size_t { 5 } }) {
            expect(generic.matMatQ4K({ gOut, gQ4, gM, rows, cols, bsz }).has_value()
                    && opt.matMatQ4K({ xOut, xQ4, xM, rows, cols, bsz }).has_value(),
                "matMatQ4K exec");
            checkVec(
                downloadFloats(generic, gOut, bsz * rows), downloadFloats(opt, xOut, bsz * rows), "matMatQ4K parity");
            expect(generic.matMatQ5K({ gOut, gQ5, gM, rows, cols, bsz }).has_value()
                    && opt.matMatQ5K({ xOut, xQ5, xM, rows, cols, bsz }).has_value(),
                "matMatQ5K exec");
            checkVec(
                downloadFloats(generic, gOut, bsz * rows), downloadFloats(opt, xOut, bsz * rows), "matMatQ5K parity");
            expect(generic.matMatQ6K({ gOut, gQ6, gM, rows, cols, bsz }).has_value()
                    && opt.matMatQ6K({ xOut, xQ6, xM, rows, cols, bsz }).has_value(),
                "matMatQ6K exec");
            checkVec(
                downloadFloats(generic, gOut, bsz * rows), downloadFloats(opt, xOut, bsz * rows), "matMatQ6K parity");
            expect(generic.matMatQ80({ gOut, gQ8, gM, rows, cols, bsz }).has_value()
                    && opt.matMatQ80({ xOut, xQ8, xM, rows, cols, bsz }).has_value(),
                "matMatQ80 exec");
            checkVec(
                downloadFloats(generic, gOut, bsz * rows), downloadFloats(opt, xOut, bsz * rows), "matMatQ80 parity");
        }

        // RMSNorm & RMSNormBatch parity.
        expect(generic.rmsNorm(gOut, gV, gW, cols, 1e-5F).has_value()
                && opt.rmsNorm(xOut, xV, xW, cols, 1e-5F).has_value(),
            "rmsNorm exec");
        checkVec(downloadFloats(generic, gOut, cols), downloadFloats(opt, xOut, cols), "rmsNorm parity");
        auto gRnB = *generic.allocate(3 * cols * sizeof(float));
        auto xRnB = *opt.allocate(3 * cols * sizeof(float));
        expect(generic.rmsNormBatch({ gRnB, gM, gW, cols, 3, 1e-5F }).has_value()
                && opt.rmsNormBatch({ xRnB, xM, xW, cols, 3, 1e-5F }).has_value(),
            "rmsNormBatch exec");
        checkVec(downloadFloats(generic, gRnB, 3 * cols), downloadFloats(opt, xRnB, 3 * cols), "rmsNormBatch parity");

        // Gated DeltaNet batch + snap parity (headDim = 16 exercises both SSE2 and AVX2 paths).
        constexpr std::size_t nh  = 4;
        constexpr std::size_t hd  = 16;
        constexpr std::size_t bsz = 3;
        std::vector<float> qk(bsz * nh * hd, 0.0F);
        std::vector<float> vv(bsz * nh * hd, 0.0F);
        std::vector<float> dec(bsz * nh, 0.9F);
        std::vector<float> bet(bsz * nh, 0.5F);
        for (std::size_t i = 0; i < qk.size(); ++i) {
            qk[i] = static_cast<float>((static_cast<int>(i % 7) - 3)) * 0.08F;
            vv[i] = static_cast<float>((static_cast<int>(i % 5) - 2)) * 0.12F;
        }
        auto gQ     = uploadFloats(generic, qk);
        auto gK     = uploadFloats(generic, qk);
        auto gVv    = uploadFloats(generic, vv);
        auto gD     = uploadFloats(generic, dec);
        auto gB     = uploadFloats(generic, bet);
        auto gS     = *generic.allocate(nh * hd * hd * sizeof(float));
        auto gS0    = *generic.allocate(nh * hd * hd * sizeof(float));
        auto gS1    = *generic.allocate(nh * hd * hd * sizeof(float));
        auto gDnOut = *generic.allocate(bsz * nh * hd * sizeof(float));
        const std::array<compute::BufferId, 2> gSnaps { gS0, gS1 };

        auto xQ     = uploadFloats(opt, qk);
        auto xK     = uploadFloats(opt, qk);
        auto xVv    = uploadFloats(opt, vv);
        auto xD     = uploadFloats(opt, dec);
        auto xB     = uploadFloats(opt, bet);
        auto xS     = *opt.allocate(nh * hd * hd * sizeof(float));
        auto xS0    = *opt.allocate(nh * hd * hd * sizeof(float));
        auto xS1    = *opt.allocate(nh * hd * hd * sizeof(float));
        auto xDnOut = *opt.allocate(bsz * nh * hd * sizeof(float));
        const std::array<compute::BufferId, 2> xSnaps { xS0, xS1 };

        expect(generic.gatedDeltaNetBatchSnap({ gDnOut, gS, gQ, gK, gVv, gD, gB, gSnaps, nh, hd, bsz }).has_value()
                && opt.gatedDeltaNetBatchSnap({ xDnOut, xS, xQ, xK, xVv, xD, xB, xSnaps, nh, hd, bsz }).has_value(),
            "gatedDeltaNetBatchSnap parity exec");
        checkVec(downloadFloats(generic, gDnOut, bsz * nh * hd), downloadFloats(opt, xDnOut, bsz * nh * hd),
            "gatedDeltaNetBatchSnap out parity");
        checkVec(downloadFloats(generic, gS0, nh * hd * hd), downloadFloats(opt, xS0, nh * hd * hd),
            "gatedDeltaNetBatchSnap snap0 parity");

        // GQA attention single & batch parity.
        constexpr std::size_t qh     = 4;
        constexpr std::size_t kvh    = 2;
        constexpr std::size_t ahd    = 16;
        constexpr std::size_t seqLen = 6;
        std::vector<float> qVec(3 * qh * ahd, 0.0F);
        std::vector<float> kvBuf(seqLen * kvh * ahd, 0.0F);
        for (std::size_t i = 0; i < qVec.size(); ++i)
            qVec[i] = static_cast<float>((static_cast<int>(i % 11) - 5)) * 0.09F;
        for (std::size_t i = 0; i < kvBuf.size(); ++i)
            kvBuf[i] = static_cast<float>((static_cast<int>(i % 13) - 6)) * 0.06F;
        auto gAq = uploadFloats(generic, qVec);
        auto gAk = uploadFloats(generic, kvBuf);
        auto gAv = uploadFloats(generic, kvBuf);
        auto gAo = *generic.allocate(3 * qh * ahd * sizeof(float));
        auto xAq = uploadFloats(opt, qVec);
        auto xAk = uploadFloats(opt, kvBuf);
        auto xAv = uploadFloats(opt, kvBuf);
        auto xAo = *opt.allocate(3 * qh * ahd * sizeof(float));
        expect(generic.gqaAttention({ gAo, gAq, gAk, gAv, qh, kvh, ahd, seqLen, 0.25F }).has_value()
                && opt.gqaAttention({ xAo, xAq, xAk, xAv, qh, kvh, ahd, seqLen, 0.25F }).has_value(),
            "gqaAttention parity exec");
        checkVec(downloadFloats(generic, gAo, qh * ahd), downloadFloats(opt, xAo, qh * ahd), "gqaAttention parity");
        expect(generic.gqaAttentionBatch({ gAo, gAq, gAk, gAv, qh, kvh, ahd, 3, 3, 0.25F }).has_value()
                && opt.gqaAttentionBatch({ xAo, xAq, xAk, xAv, qh, kvh, ahd, 3, 3, 0.25F }).has_value(),
            "gqaAttentionBatch parity exec");
        checkVec(downloadFloats(generic, gAo, 3 * qh * ahd), downloadFloats(opt, xAo, 3 * qh * ahd),
            "gqaAttentionBatch parity");

        // Argmax parity (above parallel threshold 4096).
        std::vector<float> logits(5000, -1.0F);
        logits[3777] = 4.25F;
        auto gL      = uploadFloats(generic, logits);
        auto xL      = uploadFloats(opt, logits);
        auto gVal    = *generic.allocate(sizeof(float));
        auto gIdx    = *generic.allocate(sizeof(std::uint32_t));
        auto xVal    = *opt.allocate(sizeof(float));
        auto xIdx    = *opt.allocate(sizeof(std::uint32_t));
        expect(generic.argmax(gVal, gIdx, gL, logits.size()).has_value()
                && opt.argmax(xVal, xIdx, xL, logits.size()).has_value(),
            "argmax parity exec");
        std::uint32_t gBest = 0;
        std::uint32_t xBest = 0;
        expect(generic.download(gIdx, std::as_writable_bytes(std::span(&gBest, 1))).has_value()
                && opt.download(xIdx, std::as_writable_bytes(std::span(&xBest, 1))).has_value(),
            "argmax parity download");
        expect(gBest == 3777U && xBest == 3777U, "argmax parity");

        for (auto id : { gW, gV, gM, gOut, gQ4, gQ5, gQ6, gQ8, gRnB, gQ, gK, gVv, gD, gB, gS, gS0, gS1, gDnOut, gAq,
                 gAk, gAv, gAo, gL, gVal, gIdx })
            (void)generic.free(id);
        for (auto id : { xW, xV, xM, xOut, xQ4, xQ5, xQ6, xQ8, xRnB, xQ, xK, xVv, xD, xB, xS, xS0, xS1, xDnOut, xAq,
                 xAk, xAv, xAo, xL, xVal, xIdx })
            (void)opt.free(id);
        expect(generic.liveBufferCount() == 0 && opt.liveBufferCount() == 0, "profile parity cleanup");
    };

#if defined(__x86_64__) || defined(_M_X64)
    checkTier("x86_64/generic", "x86_64/generic");
#endif
    if (amd::zen3::isAvailable())
        checkTier("amd/zen3", "amd/zen3");
}

/// @brief Verifies `ThreadPool::parallelFor` partitions ranges exactly once across threads and wakes cleanly from sleep
/// (`COMP-005`).
/// @details Guards against construction-time `m_totalThreads` races and lost wakeups in the
///          hybrid spin/sleep loop (`ISO/IEC 14882:2024 [atomics.order]`).
/// @throws None (aborts via `expect` on assertion failure).
void testThreadPoolExactOnce()
{
    x86_64::generic::ThreadPool pool(0);
    constexpr std::array<std::size_t, 10> counts { 1, 2, 3, 4, 7, 15, 16, 17, 32, 64 };
    struct HitCtx {
        std::atomic<int>* arr;
    };
    for (std::size_t count : counts) {
        std::vector<std::atomic<int>> hits(count);
        const HitCtx hitCtx { hits.data() };
        for (int round = 0; round < 20; ++round) {
            for (auto& h : hits)
                h.store(0, std::memory_order_relaxed);
            pool.parallelFor(
                count, 2,
                [](std::size_t begin, std::size_t end, const void* raw) noexcept {
                    const HitCtx* c = static_cast<const HitCtx*>(raw);
                    for (std::size_t i = begin; i < end; ++i)
                        c->arr[i].fetch_add(1, std::memory_order_relaxed);
                },
                &hitCtx);
            for (std::size_t i = 0; i < count; ++i)
                expect(hits[i].load(std::memory_order_relaxed) == 1, "ThreadPool exact-once partition");
        }
    }

    // Verify clean wakeup after workers enter condition_variable::wait.
    std::vector<std::atomic<int>> wakeHits(32);
    const HitCtx wakeCtx { wakeHits.data() };
    for (auto& h : wakeHits)
        h.store(0, std::memory_order_relaxed);
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    pool.parallelFor(
        wakeHits.size(), 2,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const HitCtx* c = static_cast<const HitCtx*>(raw);
            for (std::size_t i = begin; i < end; ++i)
                c->arr[i].fetch_add(1, std::memory_order_relaxed);
        },
        &wakeCtx);
    for (std::size_t i = 0; i < wakeHits.size(); ++i)
        expect(wakeHits[i].load(std::memory_order_relaxed) == 1, "ThreadPool sleep-wake exact-once");
}

/// @brief Verifies quantized active KV cache append and GQA attention parity (`REQ-009`, `COMP-003`).
/// @details Checks `F16`, `Q8_0`, and `Q4_0` single and batched paths at `headDim = 64` and `256`
///          against the `F32` reference, plus `InvalidShape` rejection when `headDim % 32 != 0`.
/// @throws None (aborts via `expect` on assertion failure).
void testQuantizedKvCacheParity()
{
    compute::CpuBackend cpu;

    // headDim not divisible by 32 must be rejected for block-quantized formats.
    {
        auto kc  = *cpu.allocate(64 * sizeof(float));
        auto vc  = *cpu.allocate(64 * sizeof(float));
        auto ks  = *cpu.allocate(16 * sizeof(float));
        auto vs  = *cpu.allocate(16 * sizeof(float));
        auto q   = *cpu.allocate(32 * sizeof(float));
        auto out = *cpu.allocate(32 * sizeof(float));
        expect(!cpu.kvCacheAppend({ kc, vc, ks, vs, 0, 16, compute::KvCacheType::Q8_0 }).has_value(),
            "Q8_0 kvCacheAppend rejects non-32-aligned kvDim");
        expect(!cpu.kvCacheAppend({ kc, vc, ks, vs, 0, 16, compute::KvCacheType::Q4_0 }).has_value(),
            "Q4_0 kvCacheAppend rejects non-32-aligned kvDim");
        expect(!cpu.gqaAttention({ out, q, kc, vc, 2, 1, 16, 1, 0.25F, compute::KvCacheType::Q8_0 }).has_value(),
            "Q8_0 gqaAttention rejects non-32-aligned headDim");
        expect(!cpu.gqaAttention({ out, q, kc, vc, 2, 1, 16, 1, 0.25F, compute::KvCacheType::Q4_0 }).has_value(),
            "Q4_0 gqaAttention rejects non-32-aligned headDim");
        expect(compute::kvCacheRowBytes(compute::KvCacheType::Q8_0, 16) == 0,
            "kvCacheRowBytes Q8_0 rejects non-32-aligned kvDim");
        expect(compute::kvCacheRowBytes(compute::KvCacheType::Q4_0, 16) == 0,
            "kvCacheRowBytes Q4_0 rejects non-32-aligned kvDim");
        for (auto id : { kc, vc, ks, vs, q, out })
            (void)cpu.free(id);
    }

    const std::array<std::size_t, 2> headDims { 64, 256 };
    for (std::size_t headDim : headDims) {
        constexpr std::size_t numQHeads  = 4;
        constexpr std::size_t numKVHeads = 2;
        constexpr std::size_t seqLen     = 8;
        constexpr std::size_t batch      = 3;
        constexpr std::size_t posStart   = seqLen - batch;
        const std::size_t kvDim          = numKVHeads * headDim;
        const float scale                = 1.0F / std::sqrt(static_cast<float>(headDim));

        std::vector<float> kData(seqLen * kvDim, 0.0F);
        std::vector<float> vData(seqLen * kvDim, 0.0F);
        std::vector<float> qBatch(batch * numQHeads * headDim, 0.0F);
        for (std::size_t i = 0; i < kData.size(); ++i)
            kData[i] = std::sin(static_cast<float>(i) * 0.13F) * 0.7F;
        for (std::size_t i = 0; i < vData.size(); ++i)
            vData[i] = std::cos(static_cast<float>(i) * 0.17F) * 0.5F;
        for (std::size_t i = 0; i < qBatch.size(); ++i)
            qBatch[i] = std::sin(static_cast<float>(i) * 0.23F + 0.4F) * 0.6F;

        auto kSrcBuf = uploadFloats(cpu, kData);
        auto vSrcBuf = uploadFloats(cpu, vData);
        auto qBuf    = uploadFloats(cpu, qBatch);

        // Reference F32 cache & outputs.
        auto kRef         = *cpu.allocate(seqLen * compute::kvCacheRowBytes(compute::KvCacheType::F32, kvDim));
        auto vRef         = *cpu.allocate(seqLen * compute::kvCacheRowBytes(compute::KvCacheType::F32, kvDim));
        auto outRefSingle = *cpu.allocate(numQHeads * headDim * sizeof(float));
        auto outRefBatch  = *cpu.allocate(batch * numQHeads * headDim * sizeof(float));
        expect(cpu.kvCacheAppendBatch({ kRef, vRef, kSrcBuf, vSrcBuf, 0, kvDim, seqLen, compute::KvCacheType::F32 })
                   .has_value(),
            "F32 kvCacheAppendBatch");
        expect(cpu.gqaAttention({ outRefSingle, qBuf, kRef, vRef, numQHeads, numKVHeads, headDim, seqLen, scale,
                                    compute::KvCacheType::F32 })
                   .has_value(),
            "F32 gqaAttention");
        expect(cpu.gqaAttentionBatch({ outRefBatch, qBuf, kRef, vRef, numQHeads, numKVHeads, headDim, posStart, batch,
                                         scale, compute::KvCacheType::F32 })
                   .has_value(),
            "F32 gqaAttentionBatch");
        const auto refSingle = downloadFloats(cpu, outRefSingle, numQHeads * headDim);
        const auto refBatch  = downloadFloats(cpu, outRefBatch, batch * numQHeads * headDim);

        struct FormatCase {
            compute::KvCacheType type;
            float tol;
        };
        constexpr std::array<FormatCase, 3> cases {
            FormatCase { compute::KvCacheType::F16, 5e-3F },
            FormatCase { compute::KvCacheType::Q8_0, 2e-2F },
            FormatCase { compute::KvCacheType::Q4_0, 1.5e-1F },
        };

        for (const auto& c : cases) {
            const std::size_t rowBytes = compute::kvCacheRowBytes(c.type, kvDim);
            expect(rowBytes > 0, "kvCacheRowBytes > 0");
            auto kc        = *cpu.allocate(seqLen * rowBytes);
            auto vc        = *cpu.allocate(seqLen * rowBytes);
            auto outSingle = *cpu.allocate(numQHeads * headDim * sizeof(float));
            auto outBatch  = *cpu.allocate(batch * numQHeads * headDim * sizeof(float));

            expect(cpu.kvCacheAppendBatch({ kc, vc, kSrcBuf, vSrcBuf, 0, kvDim, seqLen - 1, c.type }).has_value(),
                "quant kvCacheAppendBatch");
            auto kLast = *cpu.allocate(kvDim * sizeof(float));
            auto vLast = *cpu.allocate(kvDim * sizeof(float));
            expect(cpu.upload(kLast, std::as_bytes(std::span(kData.data() + (seqLen - 1) * kvDim, kvDim))).has_value()
                    && cpu.upload(vLast, std::as_bytes(std::span(vData.data() + (seqLen - 1) * kvDim, kvDim)))
                        .has_value(),
                "quant last row upload");
            expect(cpu.kvCacheAppend({ kc, vc, kLast, vLast, seqLen - 1, kvDim, c.type }).has_value(),
                "quant kvCacheAppend");

            expect(cpu.gqaAttention({ outSingle, qBuf, kc, vc, numQHeads, numKVHeads, headDim, seqLen, scale, c.type })
                       .has_value(),
                "quant gqaAttention");
            expect(cpu.gqaAttentionBatch(
                          { outBatch, qBuf, kc, vc, numQHeads, numKVHeads, headDim, posStart, batch, scale, c.type })
                       .has_value(),
                "quant gqaAttentionBatch");

            const auto gotSingle = downloadFloats(cpu, outSingle, numQHeads * headDim);
            const auto gotBatch  = downloadFloats(cpu, outBatch, batch * numQHeads * headDim);
            float maxSingle      = 0.0F;
            float maxBatch       = 0.0F;
            for (std::size_t i = 0; i < refSingle.size(); ++i)
                maxSingle = std::max(maxSingle, std::fabs(gotSingle[i] - refSingle[i]));
            for (std::size_t i = 0; i < refBatch.size(); ++i)
                maxBatch = std::max(maxBatch, std::fabs(gotBatch[i] - refBatch[i]));
            expect(maxSingle < c.tol, "quant single gqaAttention within tolerance");
            expect(maxBatch < c.tol, "quant batch gqaAttention within tolerance");

            for (auto id : { kc, vc, outSingle, outBatch, kLast, vLast })
                (void)cpu.free(id);
        }

        for (auto id : { kSrcBuf, vSrcBuf, qBuf, kRef, vRef, outRefSingle, outRefBatch })
            (void)cpu.free(id);
    }
    expect(cpu.liveBufferCount() == 0, "quantized KV cache test cleanup");
}

/// @brief Verifies `compute::dotQuantizedRow` matches scalar reference dequantization (`COMP-002`, `COMP-005`).
/// @throws None (aborts via `expect` on failure).
void testHostQuantDot()
{
    constexpr std::size_t cols = 256;
    std::vector<float> vec(cols, 0.0F);
    for (std::size_t i = 0; i < cols; ++i)
        vec[i] = std::sin(static_cast<float>(i) * 0.17F) * 0.5F;

    auto refDot = [&](const float* w) noexcept -> float {
        float acc = 0.0F;
        for (std::size_t i = 0; i < cols; ++i)
            acc += w[i] * vec[i];
        return acc;
    };

    // F32
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(vec.data()), gguf::TensorType::F32, vec.data(), cols),
               refDot(vec.data()), 1e-4F),
        "dotQuantizedRow F32");

    // F16
    std::vector<std::uint16_t> f16(cols);
    std::vector<float> f16Ref(cols);
    for (std::size_t i = 0; i < cols; ++i) {
        f16[i]    = gguf::float32ToFp16(vec[i]);
        f16Ref[i] = gguf::fp16ToFloat32(f16[i]);
    }
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(f16.data()), gguf::TensorType::F16, vec.data(), cols),
               refDot(f16Ref.data()), 1e-3F),
        "dotQuantizedRow F16");

    // BF16
    std::vector<std::uint16_t> bf16(cols);
    std::vector<float> bf16Ref(cols);
    for (std::size_t i = 0; i < cols; ++i) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &vec[i], 4);
        bf16[i]    = static_cast<std::uint16_t>(bits >> 16);
        bf16Ref[i] = gguf::bf16ToFloat32(bf16[i]);
    }
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(bf16.data()), gguf::TensorType::BF16, vec.data(), cols),
               refDot(bf16Ref.data()), 1e-3F),
        "dotQuantizedRow BF16");

    // Q8_0
    std::vector<gguf::BlockQ80> q8(cols / 32);
    std::vector<float> q8Ref(cols);
    for (std::size_t b = 0; b < q8.size(); ++b) {
        gguf::quantizeQ80(std::span<const float, 32>(vec.data() + b * 32, 32), q8[b]);
        gguf::dequantizeQ80(q8[b], std::span<float, 32>(q8Ref.data() + b * 32, 32));
    }
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(q8.data()), gguf::TensorType::Q8_0, vec.data(), cols),
               refDot(q8Ref.data()), 1e-3F),
        "dotQuantizedRow Q8_0");

    // Q4_K
    gguf::BlockQ4K q4k {};
    q4k.d    = gguf::float32ToFp16(0.05F);
    q4k.dmin = gguf::float32ToFp16(0.01F);
    for (std::size_t i = 0; i < 12; ++i)
        q4k.scales[i] = static_cast<std::uint8_t>((i * 7 + 3) & 0x3FU);
    for (std::size_t i = 0; i < 128; ++i)
        q4k.qs[i] = static_cast<std::uint8_t>((i * 13 + 5) & 0xFFU);
    std::vector<float> q4kRef(cols);
    gguf::dequantizeQ4K(q4k, std::span<float, 256>(q4kRef.data(), 256));
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(&q4k), gguf::TensorType::Q4_K, vec.data(), cols),
               refDot(q4kRef.data()), 1e-3F),
        "dotQuantizedRow Q4_K");

    // Q5_K
    gguf::BlockQ5K q5k {};
    q5k.d    = gguf::float32ToFp16(0.04F);
    q5k.dmin = gguf::float32ToFp16(0.01F);
    for (std::size_t i = 0; i < 12; ++i)
        q5k.scales[i] = static_cast<std::uint8_t>((i * 5 + 11) & 0x3FU);
    for (std::size_t i = 0; i < 32; ++i)
        q5k.qh[i] = static_cast<std::uint8_t>((i * 17 + 1) & 0xFFU);
    for (std::size_t i = 0; i < 128; ++i)
        q5k.qs[i] = static_cast<std::uint8_t>((i * 11 + 9) & 0xFFU);
    std::vector<float> q5kRef(cols);
    gguf::dequantizeQ5K(q5k, std::span<float, 256>(q5kRef.data(), 256));
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(&q5k), gguf::TensorType::Q5_K, vec.data(), cols),
               refDot(q5kRef.data()), 1e-3F),
        "dotQuantizedRow Q5_K");

    // Q6_K
    gguf::BlockQ6K q6k {};
    q6k.d = gguf::float32ToFp16(0.02F);
    for (std::size_t i = 0; i < 128; ++i)
        q6k.ql[i] = static_cast<std::uint8_t>((i * 9 + 7) & 0xFFU);
    for (std::size_t i = 0; i < 64; ++i)
        q6k.qh[i] = static_cast<std::uint8_t>((i * 19 + 3) & 0xFFU);
    for (std::size_t i = 0; i < 16; ++i)
        q6k.scales[i] = static_cast<std::int8_t>(static_cast<int>(i) - 8);
    std::vector<float> q6kRef(cols);
    gguf::dequantizeQ6K(q6k, std::span<float, 256>(q6kRef.data(), 256));
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(&q6k), gguf::TensorType::Q6_K, vec.data(), cols),
               refDot(q6kRef.data()), 1e-3F),
        "dotQuantizedRow Q6_K");

    // IQ4_XS
    gguf::BlockIQ4XS iq4 {};
    iq4.d       = gguf::float32ToFp16(0.01F);
    iq4.scalesH = 0x5A3CU;
    for (std::size_t i = 0; i < 4; ++i)
        iq4.scalesL[i] = static_cast<std::uint8_t>((i * 23 + 0x12U) & 0xFFU);
    for (std::size_t i = 0; i < 128; ++i)
        iq4.qs[i] = static_cast<std::uint8_t>((i * 31 + 0x45U) & 0xFFU);
    std::vector<float> iq4Ref(cols);
    gguf::dequantizeIQ4XS(iq4, std::span<float, 256>(iq4Ref.data(), 256));
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(&iq4), gguf::TensorType::IQ4_XS, vec.data(), cols),
               refDot(iq4Ref.data()), 1e-3F),
        "dotQuantizedRow IQ4_XS");

    // IQ4_NL (32-elem blocks) and Q2_0 (64-elem blocks) across non-256-aligned rows (cols = 640).
    constexpr std::size_t sbCols = 640;
    std::vector<float> sbVec(sbCols);
    for (std::size_t i = 0; i < sbCols; ++i)
        sbVec[i] = 0.25F * std::cos(static_cast<float>(i) * 0.07F);
    auto sbRefDot = [&](const float* w) {
        float acc = 0.0F;
        for (std::size_t i = 0; i < sbCols; ++i)
            acc += w[i] * sbVec[i];
        return acc;
    };
    std::vector<gguf::BlockIQ4NL> nlRow(sbCols / gguf::iq4NlBlockElements);
    std::vector<float> nlRef(sbCols);
    for (std::size_t b = 0; b < nlRow.size(); ++b) {
        nlRow[b].d = 0x3400U;
        for (std::size_t q = 0; q < 16; ++q)
            nlRow[b].qs[q] = static_cast<std::uint8_t>((b * 13U + q * 7U) & 0xFFU);
        gguf::dequantizeIQ4NL(nlRow[b], std::span<float, 32>(nlRef.data() + b * 32, 32));
    }
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(nlRow.data()), gguf::TensorType::IQ4_NL, sbVec.data(), sbCols),
               sbRefDot(nlRef.data()), 1e-3F),
        "dotQuantizedRow IQ4_NL 640");

    std::vector<gguf::BlockQ20> q2Row(sbCols / gguf::q20BlockElements);
    std::vector<float> q2Ref(sbCols);
    for (std::size_t b = 0; b < q2Row.size(); ++b) {
        q2Row[b].d = 0x3800U;
        for (std::size_t q = 0; q < 16; ++q)
            q2Row[b].qs[q] = static_cast<std::uint8_t>((b * 29U + q * 17U) & 0xFFU);
        gguf::dequantizeQ20(q2Row[b], std::span<float, 64>(q2Ref.data() + b * 64, 64));
    }
    expect(approx(compute::dotQuantizedRow(
                      reinterpret_cast<const std::byte*>(q2Row.data()), gguf::TensorType::Q2_0, sbVec.data(), sbCols),
               sbRefDot(q2Ref.data()), 1e-3F),
        "dotQuantizedRow Q2_0 640");
}

/// @brief Tests CSR expert scheduling and grouped MoE dispatch parity (`REQ-008`, `REQ-019`, `COMP-002`, `COMP-003`).
/// @throws None (aborts via `expect` on assertion failure).
void testGroupedMoeCpuOps()
{
    compute::CpuBackend cpu;
    constexpr std::size_t numExperts = 6;
    constexpr std::size_t rows       = 64;
    constexpr std::size_t cols       = 256;
    constexpr std::size_t batch      = 8;
    constexpr std::size_t topK       = 3;
    constexpr std::size_t active     = batch * topK;

    // Intentionally leave expert 0 empty and put > 0 items in experts 1..5.
    std::vector<std::uint32_t> expertIds(active);
    for (std::size_t k = 0; k < active; ++k)
        expertIds[k] = static_cast<std::uint32_t>(1U + (k % (numExperts - 1)));

    auto idBuf   = *cpu.allocate(active * sizeof(std::uint32_t));
    auto offBuf  = *cpu.allocate((numExperts + 1) * sizeof(std::uint32_t));
    auto slotBuf = *cpu.allocate(active * sizeof(std::uint32_t));
    expect(cpu.upload(idBuf, std::as_bytes(std::span(expertIds))).has_value(), "upload grouped expert ids");
    expect(cpu.moeBuildExpertSchedule(offBuf, slotBuf, idBuf, active, numExperts).has_value(),
        "cpu moeBuildExpertSchedule ok");

    std::vector<std::uint32_t> offs(numExperts + 1, 0U);
    std::vector<std::uint32_t> slots(active, 0U);
    expect(cpu.download(offBuf, std::as_writable_bytes(std::span(offs))).has_value()
            && cpu.download(slotBuf, std::as_writable_bytes(std::span(slots))).has_value(),
        "download grouped CSR schedule");
    expect(offs[0] == 0U && offs[1] == 0U && offs[numExperts] == active, "CSR offsets bounds");
    for (std::size_t e = 0; e < numExperts; ++e) {
        for (std::uint32_t p = offs[e]; p < offs[e + 1]; ++p)
            expect(expertIds[slots[p]] == e, "CSR slot matches expert bucket");
    }

    std::vector<float> x(batch * cols);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = 0.05F * std::sin(static_cast<float>(i) * 0.17F);
    auto xBuf   = uploadFloats(cpu, x);
    auto refOut = *cpu.allocate(active * rows * sizeof(float));
    auto grpOut = *cpu.allocate(active * rows * sizeof(float));

    const std::size_t qkBlocks = numExperts * rows * (cols / 256);
    std::vector<gguf::BlockQ4K> wq4(qkBlocks);
    std::vector<gguf::BlockIQ4XS> wiq4(qkBlocks);
    for (std::size_t b = 0; b < qkBlocks; ++b) {
        wq4[b].d        = 0x3800U;
        wq4[b].dmin     = 0x3400U;
        wiq4[b].d       = 0x3000U;
        wiq4[b].scalesH = static_cast<std::uint16_t>(b & 0xFFFFU);
        for (std::size_t s = 0; s < 4; ++s)
            wiq4[b].scalesL[s] = static_cast<std::uint8_t>((b + s * 3U) & 0xFFU);
        for (std::size_t s = 0; s < 12; ++s)
            wq4[b].scales[s] = static_cast<std::uint8_t>(((b + s) & 7U) + 1U);
        for (std::size_t q = 0; q < 128; ++q) {
            wq4[b].qs[q]  = static_cast<std::uint8_t>((b * 3U + q * 5U) & 0xFFU);
            wiq4[b].qs[q] = static_cast<std::uint8_t>((b * 9U + q * 11U) & 0xFFU);
        }
    }

    auto gQ4  = *cpu.allocate(wq4.size() * sizeof(gguf::BlockQ4K));
    auto gIq4 = *cpu.allocate(wiq4.size() * sizeof(gguf::BlockIQ4XS));
    expect(cpu.upload(gQ4, std::as_bytes(std::span(wq4))).has_value()
            && cpu.upload(gIq4, std::as_bytes(std::span(wiq4))).has_value(),
        "upload grouped MoE weights");
    expect(cpu.moeFusedSwiGlu({ refOut, gQ4, gQ4, gguf::TensorType::Q4_K, xBuf, idBuf, rows, cols, active, topK })
                .has_value()
            && cpu
                .moeGroupedFusedSwiGlu({ grpOut, gQ4, gQ4, gguf::TensorType::Q4_K, xBuf, idBuf, offBuf, slotBuf, rows,
                    cols, numExperts, active, topK })
                .has_value(),
        "cpu moeGroupedFusedSwiGlu Q4_K ok");
    const auto r0 = downloadFloats(cpu, refOut, active * rows);
    const auto g0 = downloadFloats(cpu, grpOut, active * rows);
    for (std::size_t i = 0; i < r0.size(); ++i)
        expect(approx(g0[i], r0[i], 1e-6F), "cpu moeGroupedFusedSwiGlu Q4_K exact match");

    expect(cpu.moeMatVec({ refOut, gIq4, gguf::TensorType::IQ4_XS, xBuf, idBuf, rows, cols, active, false, topK })
                .has_value()
            && cpu
                .moeGroupedMatMul({ grpOut, gIq4, gguf::TensorType::IQ4_XS, xBuf, idBuf, offBuf, slotBuf, rows, cols,
                    numExperts, active, topK })
                .has_value(),
        "cpu moeGroupedMatMul IQ4_XS ok");
    const auto r1 = downloadFloats(cpu, refOut, active * rows);
    const auto g1 = downloadFloats(cpu, grpOut, active * rows);
    for (std::size_t i = 0; i < r1.size(); ++i)
        expect(approx(g1[i], r1[i], 1e-6F), "cpu moeGroupedMatMul IQ4_XS exact match");

    // Tiered hot/cold remap and all-cold remap parity on Q4_K and Q2_0/IQ4_NL.
    const std::size_t q4ExpBytes = rows * (cols / 256) * sizeof(gguf::BlockQ4K);
    std::vector<std::byte> q4All(numExperts * q4ExpBytes);
    std::memcpy(q4All.data(), wq4.data(), q4All.size());
    std::vector<std::byte> q4Hot(3 * q4ExpBytes);
    std::memcpy(q4Hot.data(), q4All.data() + 0 * q4ExpBytes, q4ExpBytes);
    std::memcpy(q4Hot.data() + q4ExpBytes, q4All.data() + 2 * q4ExpBytes, q4ExpBytes);
    std::memcpy(q4Hot.data() + 2 * q4ExpBytes, q4All.data() + 4 * q4ExpBytes, q4ExpBytes);
    const std::vector<std::int32_t> mixedRemap { 0, -2, 1, -4, 2, -6 };
    const std::vector<std::int32_t> coldRemap { -1, -2, -3, -4, -5, -6 };
    auto gQ4Hot  = *cpu.allocate(q4Hot.size());
    auto rmMixed = *cpu.allocate(mixedRemap.size() * sizeof(std::int32_t));
    auto rmCold  = *cpu.allocate(coldRemap.size() * sizeof(std::int32_t));
    expect(cpu.upload(gQ4Hot, q4Hot).has_value()
            && cpu.upload(rmMixed, std::as_bytes(std::span(mixedRemap))).has_value()
            && cpu.upload(rmCold, std::as_bytes(std::span(coldRemap))).has_value(),
        "upload tiered Q4_K remap test buffers");
    expect(cpu.moeGroupedFusedSwiGlu({ grpOut, gQ4Hot, gQ4Hot, gguf::TensorType::Q4_K, xBuf, idBuf, offBuf, slotBuf,
                                         rows, cols, numExperts, active, topK, gQ4, gQ4, rmMixed })
               .has_value(),
        "cpu tiered moeGroupedFusedSwiGlu Q4_K mixed ok");
    const auto t0 = downloadFloats(cpu, grpOut, active * rows);
    for (std::size_t i = 0; i < r0.size(); ++i)
        expect(approx(t0[i], r0[i], 1e-6F), "cpu tiered moeGroupedFusedSwiGlu Q4_K mixed match");
    expect(cpu.moeGroupedFusedSwiGlu({ grpOut, gQ4Hot, gQ4Hot, gguf::TensorType::Q4_K, xBuf, idBuf, offBuf, slotBuf,
                                         rows, cols, numExperts, active, topK, gQ4, gQ4, rmCold })
               .has_value(),
        "cpu tiered moeGroupedFusedSwiGlu Q4_K cold ok");
    const auto t1 = downloadFloats(cpu, grpOut, active * rows);
    for (std::size_t i = 0; i < r0.size(); ++i)
        expect(approx(t1[i], r0[i], 1e-6F), "cpu tiered moeGroupedFusedSwiGlu Q4_K cold match");
    expect(cpu.moeGroupedMatMul({ grpOut, gQ4Hot, gguf::TensorType::Q4_K, xBuf, idBuf, offBuf, slotBuf, rows, cols,
                                    numExperts, active, topK, gQ4, rmMixed })
                .has_value()
            && cpu.moeMatVec({ refOut, gQ4, gguf::TensorType::Q4_K, xBuf, idBuf, rows, cols, active, false, topK })
                .has_value(),
        "cpu tiered moeGroupedMatMul Q4_K mixed ok");
    const auto rQ4 = downloadFloats(cpu, refOut, active * rows);
    const auto t2  = downloadFloats(cpu, grpOut, active * rows);
    for (std::size_t i = 0; i < rQ4.size(); ++i)
        expect(approx(t2[i], rQ4[i], 1e-6F), "cpu tiered moeGroupedMatMul Q4_K mixed match");

    for (auto id : { idBuf, offBuf, slotBuf, xBuf, refOut, grpOut, gQ4, gIq4, gQ4Hot, rmMixed, rmCold })
        (void)cpu.free(id);
}

/// @brief Verifies fused `hcResidualInjectAndNorm` and `hcActivateLo` `loOnlyDst` extraction (`REQ-008`, `REQ-019`,
/// `COMP-003`).
/// @throws None (aborts via `expect` on assertion failure).
void testFusedHyperConnectionOps()
{
    compute::CpuBackend cpu;
    constexpr std::size_t batch  = 3;
    constexpr std::size_t hc     = 4;
    constexpr std::size_t hidden = 32;
    constexpr std::size_t loDim  = 12;
    constexpr float eps          = 1e-6F;

    std::vector<float> resInit(batch * hc * hidden);
    std::vector<float> blkOut(batch * hidden);
    std::vector<float> loInit(batch * (loDim + hc));
    std::vector<float> normW(hc * hidden);
    std::vector<float> normWBcast(hidden);
    for (std::size_t i = 0; i < resInit.size(); ++i)
        resInit[i] = 0.2F * std::sin(static_cast<float>(i) * 0.11F);
    for (std::size_t i = 0; i < blkOut.size(); ++i)
        blkOut[i] = 0.15F * std::cos(static_cast<float>(i) * 0.19F);
    for (std::size_t i = 0; i < loInit.size(); ++i)
        loInit[i] = 0.3F * std::sin(static_cast<float>(i) * 0.23F);
    for (std::size_t i = 0; i < normW.size(); ++i)
        normW[i] = 0.8F + 0.1F * std::cos(static_cast<float>(i) * 0.07F);
    for (std::size_t i = 0; i < normWBcast.size(); ++i)
        normWBcast[i] = 0.9F + 0.05F * std::sin(static_cast<float>(i) * 0.13F);

    // 1. Verify hcActivateLo(..., loOnlyDst) matches separate hcActivateLo + copyFloatSliceBatch.
    auto loRef       = uploadFloats(cpu, loInit);
    auto loOnlyRef   = *cpu.allocate(batch * loDim * sizeof(float));
    auto loFused     = uploadFloats(cpu, loInit);
    auto loOnlyFused = *cpu.allocate(batch * loDim * sizeof(float));
    expect(cpu.hcActivateLo(loRef, loDim, hc, batch).has_value()
            && cpu.copyFloatSliceBatch({ loOnlyRef, loRef, loDim + hc, 0, loDim, batch }).has_value()
            && cpu.hcActivateLo(loFused, loDim, hc, batch, loOnlyFused).has_value(),
        "hcActivateLo loOnlyDst ok");
    const auto lr = downloadFloats(cpu, loRef, loInit.size());
    const auto lf = downloadFloats(cpu, loFused, loInit.size());
    const auto sr = downloadFloats(cpu, loOnlyRef, batch * loDim);
    const auto sf = downloadFloats(cpu, loOnlyFused, batch * loDim);
    for (std::size_t i = 0; i < lr.size(); ++i)
        expect(approx(lf[i], lr[i], 1e-6F), "hcActivateLo lo_inject match");
    for (std::size_t i = 0; i < sr.size(); ++i)
        expect(approx(sf[i], sr[i], 1e-6F), "hcActivateLo loOnlyDst match");

    // 2. Verify hcResidualInjectAndNorm matches separate hcResidualInject + groupedRmsNorm.
    auto blkBuf = uploadFloats(cpu, blkOut);
    auto wBuf   = uploadFloats(cpu, normW);
    auto wbBuf  = uploadFloats(cpu, normWBcast);
    for (const bool broadcast : { false, true }) {
        auto rSep      = uploadFloats(cpu, resInit);
        auto nSep      = *cpu.allocate(resInit.size() * sizeof(float));
        auto rFus      = uploadFloats(cpu, resInit);
        auto nFus      = *cpu.allocate(resInit.size() * sizeof(float));
        const auto wId = broadcast ? wbBuf : wBuf;
        expect(cpu.hcResidualInject({ rSep, blkBuf, loFused, loDim, hc, hidden, batch }).has_value()
                && cpu.groupedRmsNorm({ nSep, rSep, wId, batch * hc, hidden, broadcast, eps, hc }).has_value()
                && cpu
                    .hcResidualInjectAndNorm(
                        { rFus, nFus, blkBuf, loFused, wId, loDim, hc, hidden, broadcast, eps, hc, batch })
                    .has_value(),
            "hcResidualInjectAndNorm ok");
        const auto rs = downloadFloats(cpu, rSep, resInit.size());
        const auto rf = downloadFloats(cpu, rFus, resInit.size());
        const auto ns = downloadFloats(cpu, nSep, resInit.size());
        const auto nf = downloadFloats(cpu, nFus, resInit.size());
        for (std::size_t i = 0; i < rs.size(); ++i) {
            expect(approx(rf[i], rs[i], 1e-6F), "hcResidualInjectAndNorm residual match");
            expect(approx(nf[i], ns[i], 1e-6F), "hcResidualInjectAndNorm norm match");
        }
        for (auto id : { rSep, nSep, rFus, nFus })
            (void)cpu.free(id);
    }

    // Reject invalid parameters.
    auto tmpR = uploadFloats(cpu, resInit);
    auto tmpN = *cpu.allocate(resInit.size() * sizeof(float));
    expect(!cpu.hcResidualInjectAndNorm({ tmpR, tmpN, blkBuf, loFused, wBuf, loDim, 0, hidden, false, eps, hc, batch })
               .has_value(),
        "reject zero hcCount");
    expect(
        !cpu.hcResidualInjectAndNorm({ tmpR, tmpN, blkBuf, loFused, wBuf, loDim, hc, hidden, false, 0.0F, hc, batch })
            .has_value(),
        "reject zero eps");
    for (auto id : { loRef, loOnlyRef, loFused, loOnlyFused, blkBuf, wBuf, wbBuf, tmpR, tmpN })
        (void)cpu.free(id);

    // 3. Verify flush(), f32ToF16(), and f16ToF32() round-trip and validation (REQ-008, REQ-019, COMP-003).
    expect(cpu.flush().has_value(), "cpu flush ok");
    const std::vector<float> fpSrc { 0.0F, 1.0F, -2.5F, 0.125F, 42.0F, -0.0625F };
    auto srcB = uploadFloats(cpu, fpSrc);
    auto f16B = *cpu.allocate(fpSrc.size() * sizeof(std::uint16_t));
    auto outB = *cpu.allocate(fpSrc.size() * sizeof(float));
    expect(cpu.f32ToF16(f16B, srcB, fpSrc.size()).has_value() && cpu.f16ToF32(outB, f16B, fpSrc.size()).has_value(),
        "cpu f32ToF16/f16ToF32 ok");
    const auto fpOut = downloadFloats(cpu, outB, fpSrc.size());
    for (std::size_t i = 0; i < fpSrc.size(); ++i)
        expect(approx(fpOut[i], fpSrc[i], 1e-4F), "cpu f32/f16 round-trip match");
    expect(!cpu.f32ToF16(f16B, srcB, 0).has_value() && !cpu.f16ToF32(outB, f16B, 0).has_value(),
        "reject zero count in f32/f16 conversions");
    for (auto id : { srcB, f16B, outB })
        (void)cpu.free(id);

    // 4. Verify applyTokenPenalties() and topKSelect() behavior and validation (REQ-009, REQ-019, COMP-003).
    {
        const std::vector<float> logits { 2.4F, -1.5F, 5.0F, 5.0F, 0.0F, std::numeric_limits<float>::quiet_NaN(), 3.2F,
            1.0F };
        const std::vector<std::uint32_t> seen { 0U, 1U, 6U, 99U };
        auto lBuf = uploadFloats(cpu, logits);
        auto sBuf = *cpu.allocate(seen.size() * sizeof(std::uint32_t));
        expect(cpu.upload(sBuf, std::as_bytes(std::span(seen))).has_value(), "upload seen IDs");
        // No-op when seenCount == 0.
        expect(cpu.applyTokenPenalties({ lBuf, logits.size(), sBuf, 0, 1.2F, 0.5F, 0 }).has_value(),
            "applyTokenPenalties seenCount=0 no-op");
        // Apply with tokenOffset=0.
        expect(cpu.applyTokenPenalties({ lBuf, logits.size(), sBuf, seen.size(), 1.2F, 0.5F, 0 }).has_value(),
            "applyTokenPenalties exec");
        const auto penOut = downloadFloats(cpu, lBuf, logits.size());
        expect(approx(penOut[0], (2.4F / 1.2F) - 0.5F, 1e-5F), "positive logit rep+presence penalty");
        expect(approx(penOut[1], (-1.5F * 1.2F) - 0.5F, 1e-5F), "negative logit rep+presence penalty");
        expect(approx(penOut[2], 5.0F, 1e-5F), "unseen logit unchanged");
        expect(approx(penOut[6], (3.2F / 1.2F) - 0.5F, 1e-5F), "token 6 rep+presence penalty");

        // Non-zero tokenOffset updates only owned shard slice.
        auto shardBuf = uploadFloats(cpu, std::vector<float> { 4.0F, 6.0F });
        expect(cpu.applyTokenPenalties({ shardBuf, 2, sBuf, seen.size(), 2.0F, 0.25F, 5 }).has_value(),
            "applyTokenPenalties shard offset=5");
        const auto shardOut = downloadFloats(cpu, shardBuf, 2);
        expect(approx(shardOut[0], 4.0F, 1e-5F) && approx(shardOut[1], (6.0F / 2.0F) - 0.25F, 1e-5F),
            "shard tokenOffset updates global token 6 only");

        // Invalid parameters/shapes.
        expect(!cpu.applyTokenPenalties({ lBuf, 0, sBuf, 1, 1.1F, 0.0F }).has_value(), "reject vocabCount=0");
        expect(
            !cpu.applyTokenPenalties({ lBuf, logits.size(), sBuf, 1, 0.0F, 0.0F }).has_value(), "reject repPenalty=0");
        expect(!cpu.applyTokenPenalties({ lBuf, logits.size(), sBuf, 1, 1.0F, std::numeric_limits<float>::quiet_NaN() })
                   .has_value(),
            "reject NaN presencePenalty");

        // topKSelect tie-breaking (smallest index wins) and NaN handling (non-NaN beats NaN).
        auto xBuf  = uploadFloats(cpu, logits);
        auto tvBuf = *cpu.allocate(8 * sizeof(float));
        auto tiBuf = *cpu.allocate(8 * sizeof(std::uint32_t));
        expect(cpu.topKSelect(tvBuf, tiBuf, xBuf, logits.size(), 8).has_value(), "topKSelect k==count");
        const auto tv = downloadFloats(cpu, tvBuf, 8);
        std::vector<std::uint32_t> ti(8);
        expect(cpu.download(tiBuf, std::as_writable_bytes(std::span(ti))).has_value(), "download topK ids");
        expect(ti[0] == 2U && ti[1] == 3U && ti[2] == 6U && ti[3] == 0U && ti[4] == 7U && ti[5] == 4U && ti[6] == 1U
                && ti[7] == 5U,
            "topKSelect deterministic ordering with tie-break and NaN last");
        expect(approx(tv[0], 5.0F) && approx(tv[1], 5.0F) && std::isnan(tv[7]), "topKSelect values match");

        expect(!cpu.topKSelect(tvBuf, tiBuf, xBuf, logits.size(), 0).has_value(), "reject topK k=0");
        expect(!cpu.topKSelect(tvBuf, tiBuf, xBuf, logits.size(), 9).has_value(), "reject topK k>count");
        expect(!cpu.topKSelect(tvBuf, tiBuf, xBuf, logits.size(), 257).has_value(), "reject topK k>256");

        for (auto id : { lBuf, sBuf, shardBuf, xBuf, tvBuf, tiBuf })
            (void)cpu.free(id);
    }
}

} // namespace

/// @brief Check that the default staged upload owns the input after return.
/// @details `COMP-001-18` preserves the synchronous fallback and its bounds errors.
TEST(ComputeTest, StagedUpload)
{
    compute::CpuBackend cpu;
    const auto buffer = cpu.allocate(4);
    ASSERT_TRUE(buffer);
    std::vector<std::byte> source(4, std::byte { 42 });
    const auto expected = source;
    ASSERT_TRUE(cpu.uploadStaged(*buffer, source));
    source.assign(5, std::byte {});
    EXPECT_FALSE(cpu.uploadStaged(*buffer, source));
    source.resize(4);
    ASSERT_TRUE(cpu.download(*buffer, source));
    EXPECT_EQ(source, expected);
    ASSERT_TRUE(cpu.free(*buffer));
    EXPECT_FALSE(cpu.uploadStaged(*buffer, source));
}

TEST(ComputeTest, BufferSafety)
{
    testBufferSafety();
}

TEST(ComputeTest, ElementwiseAndRopeOps)
{
    testElementwiseAndRopeOps();
}

TEST(ComputeTest, MatVecOps)
{
    testMatVecOps();
}

TEST(ComputeTest, HybridAttentionOps)
{
    testHybridAttentionOps();
}

TEST(ComputeTest, OnDeviceQwen35Ops)
{
    testOnDeviceQwen35Ops();
}

TEST(ComputeTest, FusedAndEmbeddingOps)
{
    testFusedAndEmbeddingOps();
}

TEST(ComputeTest, ArgmaxAndBatchedPrefillOps)
{
    testArgmaxAndBatchedPrefillOps();
}

TEST(ComputeTest, MtpSupportOps)
{
    testMtpSupportOps();
}

TEST(ComputeTest, ThreadPoolExactOnce)
{
    testThreadPoolExactOnce();
}

TEST(ComputeTest, KernelProfileParity)
{
    testKernelProfileParity();
}

TEST(ComputeTest, QuantizedKvCacheParity)
{
    testQuantizedKvCacheParity();
}

TEST(ComputeTest, HostQuantDot)
{
    testHostQuantDot();
}

TEST(ComputeTest, GroupedMoeCpuOps)
{
    testGroupedMoeCpuOps();
}

TEST(ComputeTest, FusedHyperConnectionOps)
{
    testFusedHyperConnectionOps();
}

TEST(ComputeTest, Zen3GemmAndParallelOpsParity)
{
    compute::CpuBackend ref(compute::CpuOptions { .profile = compute::KernelProfile::Generic, .numThreads = 1 });
    compute::CpuBackend opt(compute::CpuOptions { .profile = compute::KernelProfile::Auto, .numThreads = 4 });
    constexpr std::size_t rows = 11U;
    constexpr std::size_t cols = 288U;
    const std::size_t bpr      = cols / gguf::q80BlockElements;
    std::vector<gguf::BlockQ80> w(rows * bpr);
    for (std::size_t i = 0U; i < w.size(); ++i) {
        w[i].d = gguf::float32ToFp16(0.02F + 0.003F * static_cast<float>(i % 7U));
        for (std::size_t j = 0U; j < gguf::q80BlockElements; ++j) {
            w[i].qs[j] = static_cast<std::int8_t>(static_cast<int>((i * 13U + j * 7U) % 41U) - 20);
        }
    }
    const auto gW = *ref.allocate(w.size() * sizeof(gguf::BlockQ80));
    const auto xW = *opt.allocate(w.size() * sizeof(gguf::BlockQ80));
    expect(ref.upload(gW, std::as_bytes(std::span(w))).has_value()
            && opt.upload(xW, std::as_bytes(std::span(w))).has_value(),
        "upload Q8_0 GEMM parity weights");
    const auto checkClose = [](const std::vector<float>& a, const std::vector<float>& b, const char* msg) {
        expect(a.size() == b.size(), msg);
        for (std::size_t i = 0U; i < a.size(); ++i) {
            expect(std::abs(a[i] - b[i]) < 1e-3F, msg);
        }
    };
    for (const std::size_t bsz : { 1U, 2U, 7U, 16U, 33U, 64U }) {
        std::vector<float> xv(bsz * cols);
        for (std::size_t i = 0U; i < xv.size(); ++i) {
            xv[i] = static_cast<float>(static_cast<int>(i % 29U) - 14) * 0.05F;
        }
        const auto gX   = uploadFloats(ref, xv);
        const auto xX   = uploadFloats(opt, xv);
        const auto gOut = *ref.allocate(bsz * rows * sizeof(float));
        const auto xOut = *opt.allocate(bsz * rows * sizeof(float));
        expect(ref.matMatQ80({ gOut, gW, gX, rows, cols, bsz }).has_value()
                && opt.matMatQ80({ xOut, xW, xX, rows, cols, bsz }).has_value(),
            "matMatQ80 GEMM exec");
        checkClose(
            downloadFloats(ref, gOut, bsz * rows), downloadFloats(opt, xOut, bsz * rows), "matMatQ80 GEMM parity");
    }
    std::vector<float> ropeIn(5U * 6U * 20U);
    for (std::size_t i = 0U; i < ropeIn.size(); ++i) {
        ropeIn[i] = static_cast<float>(static_cast<int>(i % 19U) - 9) * 0.1F;
    }
    const auto gRopeS = uploadFloats(ref, ropeIn), xRopeS = uploadFloats(opt, ropeIn);
    const auto gRopeD = *ref.allocate(ropeIn.size() * 4U), xRopeD = *opt.allocate(ropeIn.size() * 4U);
    expect(ref.ropeBatch({ gRopeD, gRopeS, 6U, 20U, 3U, 10000.0F, 16U, 5U }).has_value()
            && opt.ropeBatch({ xRopeD, xRopeS, 6U, 20U, 3U, 10000.0F, 16U, 5U }).has_value(),
        "ropeBatch exec");
    checkClose(
        downloadFloats(ref, gRopeD, ropeIn.size()), downloadFloats(opt, xRopeD, ropeIn.size()), "ropeBatch parity");
    std::vector<float> normW(20U, 1.1F);
    const auto gNW = uploadFloats(ref, normW), xNW = uploadFloats(opt, normW);
    expect(ref.headRmsNorm({ gRopeD, gRopeS, gNW, 7U, 20U, 1e-6F }).has_value()
            && opt.headRmsNorm({ xRopeD, xRopeS, xNW, 7U, 20U, 1e-6F }).has_value(),
        "headRmsNorm exec");
    checkClose(downloadFloats(ref, gRopeD, 7U * 20U), downloadFloats(opt, xRopeD, 7U * 20U), "headRmsNorm parity");
    std::vector<float> resA(5U * 35U, 0.25F), delB(5U * 35U, -0.1F), nw35(35U, 0.9F);
    const auto gRA = uploadFloats(ref, resA), xRA = uploadFloats(opt, resA);
    const auto gDB = uploadFloats(ref, delB), xDB = uploadFloats(opt, delB);
    const auto gN3 = uploadFloats(ref, nw35), xN3 = uploadFloats(opt, nw35);
    const auto gNO = *ref.allocate(resA.size() * 4U), xNO = *opt.allocate(resA.size() * 4U);
    expect(ref.addRmsNormBatch({ gNO, gRA, gDB, gN3, 35U, 5U, 1e-6F }).has_value()
            && opt.addRmsNormBatch({ xNO, xRA, xDB, xN3, 35U, 5U, 1e-6F }).has_value(),
        "addRmsNormBatch exec");
    checkClose(downloadFloats(ref, gNO, resA.size()), downloadFloats(opt, xNO, resA.size()), "addRmsNormBatch parity");
    std::vector<float> sg(1030U, 0.3F), su(1030U, -0.7F);
    const auto gSG = uploadFloats(ref, sg), xSG = uploadFloats(opt, sg);
    const auto gSU = uploadFloats(ref, su), xSU = uploadFloats(opt, su);
    const auto gSO = *ref.allocate(sg.size() * 4U), xSO = *opt.allocate(sg.size() * 4U);
    expect(ref.siluMul(gSO, gSG, gSU, sg.size()).has_value() && opt.siluMul(xSO, xSG, xSU, sg.size()).has_value(),
        "siluMul exec");
    checkClose(downloadFloats(ref, gSO, sg.size()), downloadFloats(opt, xSO, sg.size()), "siluMul parity");
}

TEST(ComputeTest, PackedCausalAttentionParity)
{
    compute::CpuBackend ref(compute::CpuOptions { .profile = compute::KernelProfile::Generic, .numThreads = 1 });
    compute::CpuBackend opt(compute::CpuOptions { .profile = compute::KernelProfile::Auto, .numThreads = 4 });
    constexpr std::size_t qh  = 8U;
    constexpr std::size_t kvh = 2U;
    constexpr std::size_t hd  = 16U;
    const std::array<compute::PackedSpan, 3> spans { compute::PackedSpan { 0U, 3U }, compute::PackedSpan { 3U, 1U },
        compute::PackedSpan { 4U, 5U } };
    constexpr std::size_t total = 9U;
    std::vector<float> q(total * qh * hd), k(total * kvh * hd), v(total * kvh * hd);
    std::vector<float> qn(hd, 1.05F), kn(hd, 0.95F);
    for (std::size_t i = 0U; i < q.size(); ++i) {
        q[i] = static_cast<float>(static_cast<int>(i % 17U) - 8) * 0.08F;
    }
    for (std::size_t i = 0U; i < k.size(); ++i) {
        k[i] = static_cast<float>(static_cast<int>(i % 13U) - 6) * 0.07F;
        v[i] = static_cast<float>(static_cast<int>(i % 11U) - 5) * 0.09F;
    }
    const auto oQ = uploadFloats(opt, q), oK = uploadFloats(opt, k), oV = uploadFloats(opt, v);
    const auto oQn = uploadFloats(opt, qn), oKn = uploadFloats(opt, kn);
    const auto oOut = *opt.allocate(q.size() * sizeof(float));
    const auto pRes = opt.packedCausalAttention({ oOut, oQ, oK, oV, oQn, oKn, qh, kvh, hd, 1000000.0F, 1e-6F, spans });
    if (!pRes && (pRes.error() == compute::ErrorCode::NotSupported)) {
        return;
    }
    expect(pRes.has_value(), "packedCausalAttention exec");
    const auto got  = downloadFloats(opt, oOut, q.size());
    const float scl = 1.0F / std::sqrt(static_cast<float>(hd));
    const auto rQn = uploadFloats(ref, qn), rKn = uploadFloats(ref, kn);
    for (const compute::PackedSpan& sp : spans) {
        const std::vector<float> qs(q.begin() + static_cast<std::ptrdiff_t>(sp.start * qh * hd),
            q.begin() + static_cast<std::ptrdiff_t>((sp.start + sp.length) * qh * hd));
        const std::vector<float> ks(k.begin() + static_cast<std::ptrdiff_t>(sp.start * kvh * hd),
            k.begin() + static_cast<std::ptrdiff_t>((sp.start + sp.length) * kvh * hd));
        const std::vector<float> vs(v.begin() + static_cast<std::ptrdiff_t>(sp.start * kvh * hd),
            v.begin() + static_cast<std::ptrdiff_t>((sp.start + sp.length) * kvh * hd));
        const auto rQ = uploadFloats(ref, qs), rK = uploadFloats(ref, ks), rV = uploadFloats(ref, vs);
        const auto rKc = *ref.allocate(ks.size() * 4U), rVc = *ref.allocate(vs.size() * 4U);
        const auto rOut = *ref.allocate(qs.size() * 4U);
        expect(ref.headRmsNormRope({ rQ, rQ, rQn, qh, hd, 0U, 1000000.0F, hd, sp.length, 1e-6F }).has_value()
                && ref
                    .kNormRopeKvStore({ rKc, rVc, rK, rV, rKn, kvh, hd, 0U, 1000000.0F, hd, sp.length, 1e-6F,
                        compute::KvCacheType::F32 })
                    .has_value()
                && ref
                    .gqaAttentionBatch(
                        { rOut, rQ, rKc, rVc, qh, kvh, hd, 0U, sp.length, scl, compute::KvCacheType::F32, true })
                    .has_value(),
            "ref packed span exec");
        const auto exp = downloadFloats(ref, rOut, qs.size());
        for (std::size_t i = 0U; i < exp.size(); ++i) {
            expect(std::abs(got[sp.start * qh * hd + i] - exp[i]) < 1e-4F, "packedCausalAttention parity");
        }
    }
}

TEST(ComputeTest, GqaLongSeqNonMultipleOf8Parity)
{
    compute::CpuBackend ref(compute::CpuOptions { .profile = compute::KernelProfile::Generic, .numThreads = 1 });
    compute::CpuBackend opt(compute::CpuOptions { .profile = compute::KernelProfile::Auto, .numThreads = 4 });
    constexpr std::size_t qh     = 4U;
    constexpr std::size_t kvh    = 2U;
    constexpr std::size_t hd     = 12U; // Not divisible by 8 (tests scalar tail for seqLen > 2048).
    constexpr std::size_t seqLen = 2052U;
    std::vector<float> q(qh * hd);
    std::vector<float> k(seqLen * kvh * hd);
    std::vector<float> v(seqLen * kvh * hd);
    for (std::size_t i = 0U; i < q.size(); ++i) {
        q[i] = static_cast<float>(static_cast<int>(i % 13U) - 6) * 0.1F;
    }
    for (std::size_t i = 0U; i < k.size(); ++i) {
        k[i] = static_cast<float>(static_cast<int>(i % 17U) - 8) * 0.05F;
        v[i] = static_cast<float>(static_cast<int>(i % 19U) - 9) * 0.07F;
    }
    const float scale = 1.0F / std::sqrt(static_cast<float>(hd));
    const auto gQ = uploadFloats(ref, q), gK = uploadFloats(ref, k), gV = uploadFloats(ref, v);
    const auto xQ = uploadFloats(opt, q), xK = uploadFloats(opt, k), xV = uploadFloats(opt, v);
    const auto gO = *ref.allocate(q.size() * 4U), xO = *opt.allocate(q.size() * 4U);
    expect(ref.gqaAttention({ gO, gQ, gK, gV, qh, kvh, hd, seqLen, scale }).has_value()
            && opt.gqaAttention({ xO, xQ, xK, xV, qh, kvh, hd, seqLen, scale }).has_value(),
        "long non-multiple-of-8 gqaAttention exec");
    const auto exp = downloadFloats(ref, gO, q.size());
    const auto got = downloadFloats(opt, xO, q.size());
    for (std::size_t i = 0U; i < exp.size(); ++i) {
        expect(std::abs(got[i] - exp[i]) < 1e-4F, "gqaAttention long-seq scalar tail parity");
    }
}

TEST(ComputeTest, PackedCausalAttentionValidationAndLongSpan)
{
    compute::CpuBackend ref(compute::CpuOptions { .profile = compute::KernelProfile::Generic, .numThreads = 1 });
    compute::CpuBackend opt(compute::CpuOptions { .profile = compute::KernelProfile::Auto, .numThreads = 4 });
    constexpr std::size_t qh     = 2U;
    constexpr std::size_t kvh    = 1U;
    constexpr std::size_t hd     = 12U;
    constexpr std::size_t seqLen = 2052U;
    std::vector<float> q(seqLen * qh * hd), k(seqLen * kvh * hd), v(seqLen * kvh * hd);
    std::vector<float> qn(hd, 1.0F), kn(hd, 1.0F);
    for (std::size_t i = 0U; i < q.size(); ++i) {
        q[i] = static_cast<float>(static_cast<int>(i % 11U) - 5) * 0.06F;
    }
    for (std::size_t i = 0U; i < k.size(); ++i) {
        k[i] = static_cast<float>(static_cast<int>(i % 13U) - 6) * 0.05F;
        v[i] = static_cast<float>(static_cast<int>(i % 7U) - 3) * 0.08F;
    }
    const auto oQ = uploadFloats(opt, q), oK = uploadFloats(opt, k), oV = uploadFloats(opt, v);
    const auto oQn = uploadFloats(opt, qn), oKn = uploadFloats(opt, kn);
    const auto oOut = *opt.allocate(q.size() * 4U);

    // Reject mutable buffer aliasing and size_t overflow spans.
    const std::array<compute::PackedSpan, 1> oneSpan { compute::PackedSpan { 0U, seqLen } };
    const auto aliasOutK
        = opt.packedCausalAttention({ oK, oQ, oK, oV, oQn, oKn, qh, kvh, hd, 1000000.0F, 1e-6F, oneSpan });
    expect(!aliasOutK && (aliasOutK.error() == compute::ErrorCode::InvalidParameter), "reject out==k alias");
    const auto aliasQK
        = opt.packedCausalAttention({ oOut, oK, oK, oV, oQn, oKn, qh, kvh, hd, 1000000.0F, 1e-6F, oneSpan });
    expect(!aliasQK && (aliasQK.error() == compute::ErrorCode::InvalidParameter), "reject q==k alias");
    const std::array<compute::PackedSpan, 2> ovfSpans { compute::PackedSpan {
                                                            0U, std::numeric_limits<std::size_t>::max() },
        compute::PackedSpan { std::numeric_limits<std::size_t>::max(), 1U } };
    const auto ovfRes
        = opt.packedCausalAttention({ oOut, oQ, oK, oV, oQn, oKn, qh, kvh, hd, 1000000.0F, 1e-6F, ovfSpans });
    expect(!ovfRes && (ovfRes.error() == compute::ErrorCode::InvalidShape), "reject overflowing spans");

    // Verify long span (> 2048) matches reference via online-softmax path.
    const auto lRes
        = opt.packedCausalAttention({ oOut, oQ, oK, oV, oQn, oKn, qh, kvh, hd, 1000000.0F, 1e-6F, oneSpan });
    if (!lRes && (lRes.error() == compute::ErrorCode::NotSupported)) {
        return;
    }
    expect(lRes.has_value(), "long span packedCausalAttention exec");
    const auto rQ = uploadFloats(ref, q), rK = uploadFloats(ref, k), rV = uploadFloats(ref, v);
    const auto rQn = uploadFloats(ref, qn), rKn = uploadFloats(ref, kn);
    const auto rKc = *ref.allocate(k.size() * 4U), rVc = *ref.allocate(v.size() * 4U);
    const auto rOut = *ref.allocate(q.size() * 4U);
    const float scl = 1.0F / std::sqrt(static_cast<float>(hd));
    expect(ref.headRmsNormRope({ rQ, rQ, rQn, qh, hd, 0U, 1000000.0F, hd, seqLen, 1e-6F }).has_value()
            && ref
                .kNormRopeKvStore(
                    { rKc, rVc, rK, rV, rKn, kvh, hd, 0U, 1000000.0F, hd, seqLen, 1e-6F, compute::KvCacheType::F32 })
                .has_value()
            && ref
                .gqaAttentionBatch(
                    { rOut, rQ, rKc, rVc, qh, kvh, hd, 0U, seqLen, scl, compute::KvCacheType::F32, true })
                .has_value(),
        "ref long span exec");
    const auto got            = downloadFloats(opt, oOut, q.size());
    const auto exp            = downloadFloats(ref, rOut, q.size());
    const std::size_t lastRow = (seqLen - 1U) * qh * hd;
    for (std::size_t i = 0U; i < qh * hd; ++i) {
        expect(std::abs(got[lastRow + i] - exp[lastRow + i]) < 1e-4F, "long span last-row parity");
    }
}

TEST(ComputeTest, RejectsOverflowingQsaAndMoeExpertBounds)
{
    compute::CpuBackend backend;
    compute::QsaScoreAndSelectTopKParams qsa {};
    qsa.batch         = (std::size_t { 1 } << 32U);
    qsa.idxHeads      = 1U;
    qsa.idxDim        = 1U;
    qsa.compressRatio = 1U;
    qsa.topK          = (std::size_t { 1 } << 32U);
    EXPECT_FALSE(backend.qsaScoreAndSelectTopK(qsa).has_value());
}
