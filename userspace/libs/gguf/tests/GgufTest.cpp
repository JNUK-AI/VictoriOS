#include "gguf/MappedFile.hpp"
#include "gguf/Quant.hpp"
#include "gguf/Reader.hpp"
#include "gguf/ShardedFile.hpp"
#include "gguf/Types.hpp"
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

/// @brief Minimal standalone test helpers for `lib/gguf` (`REQ-007`, `REQ-009`, `REQ-010`, `REQ-011`).
/// @details Uses only the C++23 standard library and POSIX file APIs with zero third-party frameworks.
namespace {

/// @brief Verifies a boolean test condition and aborts with diagnostics on failure.
/// @param[in] condition Predicate expected to evaluate to `true`.
/// @param[in] label Descriptive assertion label.
/// @throws None (stops process on failure).
void expect(bool condition, std::string_view label)
{
    EXPECT_TRUE(condition) << label;
}

/// @brief Appends a little-endian scalar value to a byte vector.
/// @tparam T Trivially copyable scalar type.
/// @param[in,out] buf Destination byte vector.
/// @param[in] value Value to encode.
/// @throws std::bad_alloc when vector growth fails.
template <typename T> void appendScalar(std::vector<std::byte>& buf, T value)
{
    const std::size_t oldSize = buf.size();
    buf.resize(oldSize + sizeof(T));
    std::memcpy(buf.data() + oldSize, &value, sizeof(T));
}

/// @brief Appends a GGUF length-prefixed UTF-8 string to a byte vector.
/// @param[in,out] buf Destination byte vector.
/// @param[in] text String contents.
/// @throws std::bad_alloc when vector growth fails.
void appendString(std::vector<std::byte>& buf, std::string_view text)
{
    appendScalar<std::uint64_t>(buf, text.size());
    const std::size_t oldSize = buf.size();
    buf.resize(oldSize + text.size());
    std::memcpy(buf.data() + oldSize, text.data(), text.size());
}

/// @brief Builds a synthetic valid GGUF v3 binary image containing metadata and Q4_K/Q6_K tensors.
/// @param[in] alignment Tensor data alignment (must be power of two).
/// @return Byte vector containing a complete GGUF v3 file.
/// @throws std::bad_alloc when buffer growth fails.
std::vector<std::byte> buildSyntheticGguf(std::uint32_t alignment = 32)
{
    std::vector<std::byte> buf;
    for (const char c : gguf::magicBytes)
        buf.push_back(static_cast<std::byte>(c));
    appendScalar<std::uint32_t>(buf, 3); // version
    appendScalar<std::uint64_t>(buf, 2); // tensor_count
    appendScalar<std::uint64_t>(buf, 3); // metadata_kv_count

    // Metadata 1: general.architecture = "qwen35"
    appendString(buf, "general.architecture");
    appendScalar<std::uint32_t>(buf, static_cast<std::uint32_t>(gguf::MetadataType::String));
    appendString(buf, "qwen35");

    // Metadata 2: general.alignment = alignment
    appendString(buf, "general.alignment");
    appendScalar<std::uint32_t>(buf, static_cast<std::uint32_t>(gguf::MetadataType::UInt32));
    appendScalar<std::uint32_t>(buf, alignment);

    // Metadata 3: bool flag
    appendString(buf, "test.flag");
    appendScalar<std::uint32_t>(buf, static_cast<std::uint32_t>(gguf::MetadataType::Bool));
    appendScalar<std::uint8_t>(buf, 1);

    // Tensor 0: Q4_K [256] at offset 0 (144 bytes)
    appendString(buf, "blk.0.q4k");
    appendScalar<std::uint32_t>(buf, 1);
    appendScalar<std::uint64_t>(buf, 256);
    appendScalar<std::uint32_t>(buf, static_cast<std::uint32_t>(gguf::TensorType::Q4_K));
    appendScalar<std::uint64_t>(buf, 0);

    // Tensor 1: Q6_K [256] at offset 160 (aligned to 32 after 144) (210 bytes)
    appendString(buf, "blk.0.q6k");
    appendScalar<std::uint32_t>(buf, 1);
    appendScalar<std::uint64_t>(buf, 256);
    appendScalar<std::uint32_t>(buf, static_cast<std::uint32_t>(gguf::TensorType::Q6_K));
    appendScalar<std::uint64_t>(buf, 160);

    while ((buf.size() % alignment) != 0)
        buf.push_back(std::byte { 0 });

    // Append payload for both tensors (160 + 210 = 370 bytes).
    buf.resize(buf.size() + 370, std::byte { 0x55 });
    return buf;
}

/// @brief Tests parsing a valid synthetic GGUF v3 buffer and validating metadata/tensor access (`GGUF-001`,
/// `GGUF-002`).
/// @throws None (aborts via `expect` on failure).
void testValidSyntheticGguf()
{
    const auto bytes = buildSyntheticGguf(32);
    const auto view  = gguf::FileView::parse(bytes);
    expect(view.has_value(), "parse valid synthetic GGUF v3");
    expect(view->version() == 3, "version is 3");
    expect(view->alignment() == 32, "alignment is 32");
    expect(view->getString("general.architecture") == "qwen35", "architecture metadata");
    expect(view->getUInt32("general.alignment") == 32U, "alignment metadata");
    expect(view->getBool("test.flag") == true, "bool metadata");
    expect(view->tensors().size() == 2, "two tensors parsed");

    const auto* q4 = view->findTensor("blk.0.q4k");
    const auto* q6 = view->findTensor("blk.0.q6k");
    expect(q4 != nullptr && q4->byteSize == 144 && q4->elementCount() == 256, "Q4_K tensor info");
    expect(q6 != nullptr && q6->byteSize == 210 && q6->elementCount() == 256, "Q6_K tensor info");
    expect(view->tensorData(*q4).size() == 144, "Q4_K tensorData span size");
    expect(view->tensorData(*q6).size() == 210, "Q6_K tensorData span size");
}

/// @brief Tests rejection of malformed headers, alignment, bounds, and overflow (`GGUF-001`, `GGUF-002`).
/// @throws None (aborts via `expect` on failure).
void testParseErrors()
{
    auto badMagic = buildSyntheticGguf();
    badMagic[0]   = std::byte { 'X' };
    expect(gguf::FileView::parse(badMagic).error() == gguf::ErrorCode::InvalidMagic, "reject bad magic");

    auto badVer              = buildSyntheticGguf();
    const std::uint32_t ver2 = 2;
    std::memcpy(badVer.data() + 4, &ver2, sizeof(ver2));
    expect(gguf::FileView::parse(badVer).error() == gguf::ErrorCode::UnsupportedVersion, "reject version 2");

    auto truncated = buildSyntheticGguf();
    truncated.pop_back();
    expect(
        gguf::FileView::parse(truncated).error() == gguf::ErrorCode::TensorOutOfBounds, "reject tensor out of bounds");

    const auto badAlign = buildSyntheticGguf(30);
    expect(gguf::FileView::parse(badAlign).error() == gguf::ErrorCode::InvalidAlignment,
        "reject non-power-of-two alignment");

    const std::array<std::uint64_t, 5> tooManyDims { 1, 2, 3, 4, 5 };
    expect(gguf::computeTensorByteSize(gguf::TensorType::F32, tooManyDims).error()
            == gguf::ErrorCode::InvalidTensorDimensions,
        "reject >4 dims");

    const std::array<std::uint64_t, 1> unalignedQ4K { 100 };
    expect(gguf::computeTensorByteSize(gguf::TensorType::Q4_K, unalignedQ4K).error()
            == gguf::ErrorCode::InvalidTensorDimensions,
        "reject Q4_K not divisible by 256");

    expect(!gguf::describeError(gguf::ErrorCode::TensorOutOfBounds).empty(), "describeError non-empty");
}

/// @brief Tests `fp16ToFloat32`, `dequantizeQ4K`, and `dequantizeQ6K` numerical correctness (`GGUF-003`).
/// @throws None (aborts via `expect` on failure).
void testQuantDequantization()
{
    expect(gguf::fp16ToFloat32(0x0000U) == 0.0F, "fp16 +0");
    expect(gguf::fp16ToFloat32(0x3C00U) == 1.0F, "fp16 1.0");
    expect(gguf::fp16ToFloat32(0xC000U) == -2.0F, "fp16 -2.0");
    expect(std::isinf(gguf::fp16ToFloat32(0x7C00U)), "fp16 +inf");
    expect(std::isnan(gguf::fp16ToFloat32(0x7E00U)), "fp16 NaN");

    gguf::BlockQ4K q4 {};
    q4.d         = 0x3C00U; // 1.0
    q4.dmin      = 0x3C00U; // 1.0
    q4.scales[0] = 2; // sub-block 0 scale = 2
    q4.scales[4] = 1; // sub-block 0 min = 1
    q4.qs[0]     = 0x05U; // low nibble = 5
    std::array<float, gguf::superBlockElements> outQ4 {};
    gguf::dequantizeQ4K(q4, outQ4);
    expect(std::abs(outQ4[0] - 9.0F) < 1e-5F, "Q4_K element 0 = 1*2*5 - 1*1 = 9");

    gguf::BlockQ5K q5 {};
    q5.d         = 0x3C00U; // 1.0
    q5.dmin      = 0x3C00U; // 1.0
    q5.scales[0] = 2; // sub-block 0 scale = 2
    q5.scales[1] = 3; // sub-block 1 scale = 3
    q5.scales[4] = 1; // sub-block 0 min = 1
    q5.scales[5] = 2; // sub-block 1 min = 2
    q5.qs[0]     = 0x45U; // low = 5, high = 4
    q5.qh[0]     = 0x03U; // u1 (bit 0) -> +16 on elem 0, u2 (bit 1) -> +16 on elem 32
    std::array<float, gguf::superBlockElements> outQ5 {};
    gguf::dequantizeQ5K(q5, outQ5);
    expect(std::abs(outQ5[0] - 41.0F) < 1e-5F, "Q5_K element 0 = 1*2*(5+16) - 1*1 = 41");
    expect(std::abs(outQ5[32] - 58.0F) < 1e-5F, "Q5_K element 32 = 1*3*(4+16) - 1*2 = 58");

    gguf::BlockQ6K q6 {};
    q6.d         = 0x3C00U; // 1.0
    q6.scales[0] = 2; // scale 0 = 2
    q6.ql[0]     = 0x05U; // low 4 bits = 5
    q6.qh[0]     = 0x02U; // high 2 bits = 2 -> (2<<4)|5 = 37 -> 37-32 = 5 -> 1*2*5 = 10
    std::array<float, gguf::superBlockElements> outQ6 {};
    gguf::dequantizeQ6K(q6, outQ6);
    expect(std::abs(outQ6[0] - 10.0F) < 1e-5F, "Q6_K element 0 = 1*2*(37-32) = 10");

    gguf::BlockQ80 q8 {};
    q8.d      = 0x3800U; // 0.5
    q8.qs[0]  = 10;
    q8.qs[31] = -7;
    std::array<float, gguf::q80BlockElements> outQ8 {};
    gguf::dequantizeQ80(q8, outQ8);
    expect(std::abs(outQ8[0] - 5.0F) < 1e-5F, "Q8_0 element 0 = 0.5*10 = 5");
    expect(std::abs(outQ8[31] + 3.5F) < 1e-5F, "Q8_0 element 31 = 0.5*(-7) = -3.5");

    // float32ToFp16 round-trip checks (zero, signed zero, normal, subnormal, infinity, NaN).
    expect(gguf::float32ToFp16(0.0F) == 0x0000U, "fp32->fp16 +0");
    expect(gguf::float32ToFp16(-0.0F) == 0x8000U, "fp32->fp16 -0");
    expect(gguf::fp16ToFloat32(gguf::float32ToFp16(1.0F)) == 1.0F, "fp32->fp16->fp32 1.0");
    expect(gguf::fp16ToFloat32(gguf::float32ToFp16(-2.5F)) == -2.5F, "fp32->fp16->fp32 -2.5");
    expect(std::abs(gguf::fp16ToFloat32(gguf::float32ToFp16(1e-5F)) - 1e-5F) < 1e-6F, "fp32->fp16->fp32 subnormal");
    expect(std::isinf(gguf::fp16ToFloat32(gguf::float32ToFp16(100000.0F))), "fp32->fp16 overflow to inf");
    expect(std::isnan(gguf::fp16ToFloat32(gguf::float32ToFp16(std::numeric_limits<float>::quiet_NaN()))),
        "fp32->fp16 NaN");

    // quantizeQ80 / dequantizeQ80 round-trip on [-2, 2].
    std::array<float, gguf::q80BlockElements> sample {};
    for (std::size_t i = 0; i < sample.size(); ++i)
        sample[i] = -2.0F + 4.0F * static_cast<float>(i) / 31.0F;
    gguf::BlockQ80 q8rt {};
    gguf::quantizeQ80(sample, q8rt);
    std::array<float, gguf::q80BlockElements> outQ8rt {};
    gguf::dequantizeQ80(q8rt, outQ8rt);
    for (std::size_t i = 0; i < sample.size(); ++i)
        expect(std::abs(outQ8rt[i] - sample[i]) < 0.02F, "Q8_0 round-trip accuracy < 0.02");

    // quantizeQ40 / dequantizeQ40 round-trip on [-2, 2] plus exact zero block.
    gguf::BlockQ40 q40rt {};
    gguf::quantizeQ40(sample, q40rt);
    std::array<float, gguf::q40BlockElements> outQ40rt {};
    gguf::dequantizeQ40(q40rt, outQ40rt);
    for (std::size_t i = 0; i < sample.size(); ++i)
        expect(std::abs(outQ40rt[i] - sample[i]) <= 0.26F, "Q4_0 round-trip accuracy <= 0.26 (max 1 step at +7*d)");

    const std::array<float, gguf::q40BlockElements> zeros {};
    gguf::BlockQ40 q40z {};
    gguf::quantizeQ40(zeros, q40z);
    std::array<float, gguf::q40BlockElements> outQ40z {};
    gguf::dequantizeQ40(q40z, outQ40z);
    for (std::size_t i = 0; i < zeros.size(); ++i)
        expect(outQ40z[i] == 0.0F, "Q4_0 zero block exact");

    // BF16 conversion (1.0 = 0x3F80, -2.5 = 0xC020).
    expect(gguf::bf16ToFloat32(0x3F80U) == 1.0F, "bf16ToFloat32 1.0");
    expect(gguf::bf16ToFloat32(0xC020U) == -2.5F, "bf16ToFloat32 -2.5");

    // IQ4_NL dequantization (d = 1.0, qs[0] = 0x80 -> low=0 (-127), high=8 (+1)).
    gguf::BlockIQ4NL iq4nl {};
    iq4nl.d     = 0x3C00U;
    iq4nl.qs[0] = 0x80U;
    std::array<float, gguf::iq4NlBlockElements> outNl {};
    gguf::dequantizeIQ4NL(iq4nl, outNl);
    expect(outNl[0] == -127.0F && outNl[16] == 1.0F, "IQ4_NL codebook lookup");

    // IQ4_XS dequantization (d = 0.5, sub-block 0 scale ls = 34 -> dl = 0.5 * 2 = 1.0, qs[0] = 0xF0 -> -127, 113).
    gguf::BlockIQ4XS iq4xs {};
    iq4xs.d          = 0x3800U; // 0.5
    iq4xs.scalesL[0] = 0x02U; // low 4 bits = 2
    iq4xs.scalesH    = 0x0002U; // high 2 bits = 2 -> ls = (2 | 32) = 34 -> ls - 32 = +2
    iq4xs.qs[0]      = 0xF0U;
    std::array<float, gguf::iq4XsBlockElements> outXs {};
    gguf::dequantizeIQ4XS(iq4xs, outXs);
    expect(outXs[0] == -127.0F && outXs[16] == 113.0F, "IQ4_XS codebook + scale lookup");

    // Q2_0 dequantisation (d = 0.5, qs[0] = 0b11_10_01_00 -> codes 0,1,2,3 -> -0.5, 0.0, +0.5, +1.0).
    gguf::BlockQ20 q20 {};
    q20.d     = 0x3800U; // 0.5
    q20.qs[0] = 0xE4U;
    std::array<float, gguf::q20BlockElements> outQ20 {};
    gguf::dequantizeQ20(q20, outQ20);
    expect(outQ20[0] == -0.5F && outQ20[1] == 0.0F && outQ20[2] == 0.5F && outQ20[3] == 1.0F, "Q2_0 codebook lookup");
    const std::array<std::uint64_t, 2> q20Dims { 640U, 4U };
    const auto q20Bytes = gguf::computeTensorByteSize(gguf::TensorType::Q2_0, q20Dims);
    expect(q20Bytes.has_value() && *q20Bytes == 40U * gguf::q20BlockBytes, "Q2_0 byte size");
    const std::array<std::uint64_t, 1> badQ20Dims { 32U };
    expect(!gguf::computeTensorByteSize(gguf::TensorType::Q2_0, badQ20Dims).has_value(), "Q2_0 misaligned rejected");
}

/// @brief Writes a minimal synthetic GGUF shard with `split.*` metadata and one F32 tensor (`GGUF-005`).
/// @param[in] splitNo Zero-based shard index.
/// @param[in] splitCount Total shard count.
/// @param[in] totalTensors Aggregate tensor count across all shards.
/// @param[in] tensorName Name of the single 4-float F32 tensor in this shard.
/// @param[in] firstVal Value written into element 0 of the tensor.
/// @return Encoded GGUF v3 byte buffer.
/// @throws std::bad_alloc when buffer growth fails.
std::vector<std::byte> buildSyntheticShard(std::uint16_t splitNo, std::uint16_t splitCount, std::uint32_t totalTensors,
    std::string_view tensorName, float firstVal)
{
    auto appendRaw = [](std::vector<std::byte>& buf, const void* ptr, std::size_t n) {
        const auto* b = static_cast<const std::byte*>(ptr);
        buf.insert(buf.end(), b, b + n);
    };
    auto appendStr = [&](std::vector<std::byte>& buf, std::string_view s) {
        const std::uint64_t len = s.size();
        appendRaw(buf, &len, sizeof(len));
        appendRaw(buf, s.data(), s.size());
    };
    auto appendU32 = [&](std::vector<std::byte>& buf, std::uint32_t v) { appendRaw(buf, &v, sizeof(v)); };
    auto appendU16 = [&](std::vector<std::byte>& buf, std::uint16_t v) { appendRaw(buf, &v, sizeof(v)); };
    auto appendU64 = [&](std::vector<std::byte>& buf, std::uint64_t v) { appendRaw(buf, &v, sizeof(v)); };

    std::vector<std::byte> buf;
    appendRaw(buf, gguf::magicBytes.data(), gguf::magicBytes.size());
    appendU32(buf, 3U); // version
    appendU64(buf, 1U); // tensor count
    appendU64(buf, 4U); // kv count

    appendStr(buf, "split.no");
    appendU32(buf, static_cast<std::uint32_t>(gguf::MetadataType::UInt16));
    appendU16(buf, splitNo);

    appendStr(buf, "split.count");
    appendU32(buf, static_cast<std::uint32_t>(gguf::MetadataType::UInt16));
    appendU16(buf, splitCount);

    appendStr(buf, "split.tensors.count");
    appendU32(buf, static_cast<std::uint32_t>(gguf::MetadataType::UInt32));
    appendU32(buf, totalTensors);

    appendStr(buf, "test.bools");
    appendU32(buf, static_cast<std::uint32_t>(gguf::MetadataType::Array));
    appendU32(buf, static_cast<std::uint32_t>(gguf::MetadataType::Bool));
    appendU64(buf, 2U);
    const std::uint8_t b0 = 1, b1 = 0;
    appendRaw(buf, &b0, 1);
    appendRaw(buf, &b1, 1);

    appendStr(buf, tensorName);
    appendU32(buf, 1U);
    appendU64(buf, 4U);
    appendU32(buf, static_cast<std::uint32_t>(gguf::TensorType::F32));
    appendU64(buf, 0U);

    while ((buf.size() % 32U) != 0U)
        buf.push_back(std::byte { 0 });

    const std::array<float, 4> payload { firstVal, 2.0F, 3.0F, 4.0F };
    appendRaw(buf, payload.data(), sizeof(payload));
    return buf;
}

/// @brief Tests 2-shard `ShardedModel::open`, cross-shard lookup, array getters, and invalid sequences (`GGUF-005`).
/// @throws None (aborts via `expect` on failure).
void testShardedModelLoading()
{
    const std::string base = "/tmp/herald_shard_test_" + std::to_string(::getpid());
    const std::string p1   = base + "-00001-of-00002.gguf";
    const std::string p2   = base + "-00002-of-00002.gguf";
    const auto s1          = buildSyntheticShard(0, 2, 2, "t.shard0", 11.0F);
    const auto s2          = buildSyntheticShard(1, 2, 2, "t.shard1", 22.0F);
    {
        std::ofstream f1(p1, std::ios::binary);
        std::ofstream f2(p2, std::ios::binary);
        f1.write(reinterpret_cast<const char*>(s1.data()), static_cast<std::streamsize>(s1.size()));
        f2.write(reinterpret_cast<const char*>(s2.data()), static_cast<std::streamsize>(s2.size()));
    }

    const auto model = gguf::ShardedModel::open(p1);
    expect(model.has_value(), "open valid 2-shard model");
    expect(model->shardCount() == 2U && model->totalTensorCount() == 2U, "2 shards and 2 tensors indexed");
    const auto* bools = model->primaryMetadata().getBoolArray("test.bools");
    expect(bools != nullptr && bools->size() == 2U && (*bools)[0] && !(*bools)[1], "typed getBoolArray accessor");

    const auto t0 = model->findTensor("t.shard0");
    const auto t1 = model->findTensor("t.shard1");
    expect(t0.has_value() && t0->shardIndex == 0U, "shard 0 tensor found");
    expect(t1.has_value() && t1->shardIndex == 1U, "shard 1 tensor found");
    model->adviseShardRandom(1U);
    model->adviseShardRandom(99U);
    model->releaseTensorPages(*t0);
    expect(!model->isShardZfs(99U), "out-of-range shard is not ZFS");
    std::array<std::byte, sizeof(float)> t1Bytes {};
    expect(model->readTensorBytes(1U, t1->data.first(sizeof(float)), t1Bytes), "pread shard 1 tensor");
    float v1Read = 0.0F;
    std::memcpy(&v1Read, t1Bytes.data(), sizeof(float));
    expect(v1Read == 22.0F, "pread shard 1 payload matches");
    float v1 = 0.0F;
    std::memcpy(&v1, t1->data.data(), sizeof(float));
    expect(v1 == 22.0F, "shard 1 payload bytes match");

    // Reject opening shard 2 directly (split.no != 0).
    const auto badStart = gguf::ShardedModel::open(p2);
    expect(!badStart.has_value() && badStart.error() == gguf::ErrorCode::InvalidShardSequence,
        "reject non-zero first shard");

    // Reject mismatched split.no in shard 2.
    const auto s2Bad = buildSyntheticShard(0, 2, 2, "t.shard1", 22.0F);
    {
        std::ofstream f2(p2, std::ios::binary | std::ios::trunc);
        f2.write(reinterpret_cast<const char*>(s2Bad.data()), static_cast<std::streamsize>(s2Bad.size()));
    }
    const auto badSeq = gguf::ShardedModel::open(p1);
    expect(!badSeq.has_value() && badSeq.error() == gguf::ErrorCode::InvalidShardSequence, "reject duplicate split.no");

    std::remove(p1.c_str());
    std::remove(p2.c_str());
}

/// @brief Tests `MappedFile::openReadOnly` round-trip using a temporary file (`GGUF-002`).
/// @throws None (aborts via `expect` on failure).
void testMappedFileRoundTrip()
{
    const std::string tmpPath = "/tmp/herald_gguf_test_" + std::to_string(::getpid()) + ".gguf";
    const auto bytes          = buildSyntheticGguf(32);
    {
        std::ofstream out(tmpPath, std::ios::binary);
        expect(out.is_open(), "create temp GGUF file");
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    const auto mapped = gguf::MappedFile::openReadOnly(tmpPath);
    expect(mapped.has_value(), "mmap temp GGUF file");
    expect(mapped->size() == bytes.size(), "mapped size matches");
    mapped->adviseRandom();
    expect(!mapped->isZfs(), "temp file in /tmp is not ZFS");
    std::array<std::byte, 16> preadBuf {};
    expect(mapped->readSubspan(mapped->bytes().first(16), preadBuf), "readSubspan first 16 bytes");
    expect(std::memcmp(preadBuf.data(), mapped->bytes().data(), 16) == 0, "readSubspan matches mmap bytes");
    mapped->releaseRange(mapped->bytes());
    const auto view = gguf::FileView::parse(mapped->bytes());
    expect(view.has_value() && view->tensors().size() == 2, "parse mapped GGUF v3");

    std::remove(tmpPath.c_str());
}

/// @brief Opportunistically smoke-tests the real pioneer model when accessible (`REQ-009`).
/// @details Skips cleanly when `/models/unsloth/Qwen3.5-4B-MTP-GGUF/Qwen3.5-4B-Q4_K_M.gguf` is not
///          mounted in the current execution environment.
/// @throws None (aborts via `expect` only when accessible file fails to parse).
void testPioneerModelSmokeIfPresent()
{
    constexpr std::string_view pioneerPath { "/models/unsloth/Qwen3.5-4B-MTP-GGUF/Qwen3.5-4B-Q4_K_M.gguf" };
    if (::access(std::string(pioneerPath).c_str(), R_OK) != 0)
        return;

    const auto mapped = gguf::MappedFile::openReadOnly(pioneerPath);
    expect(mapped.has_value(), "mmap pioneer Qwen3.5-4B-Q4_K_M.gguf");
    const auto view = gguf::FileView::parse(mapped->bytes());
    expect(view.has_value(), "parse pioneer Qwen3.5-4B-Q4_K_M.gguf");
    expect(view->version() == 3, "pioneer model is GGUF v3");
    expect(!view->metadata().empty() && !view->tensors().empty(), "pioneer model has metadata and tensors");
}

/// @brief Tests block geometry and dequantization for `IQ2_XXS`, `IQ2_XS`, `IQ2_S`, `IQ3_XXS`, `IQ3_S`, and `IQ1_M`
/// (`GGUF-003`).
void testSub4BitIqDequant()
{
    const std::array<std::uint64_t, 1> dims { gguf::superBlockElements };
    expect(gguf::computeTensorByteSize(gguf::TensorType::IQ2_XXS, dims) == gguf::iq2XxsBlockBytes, "IQ2_XXS size");
    expect(gguf::computeTensorByteSize(gguf::TensorType::IQ2_XS, dims) == gguf::iq2XsBlockBytes, "IQ2_XS size");
    expect(gguf::computeTensorByteSize(gguf::TensorType::IQ2_S, dims) == gguf::iq2SBlockBytes, "IQ2_S size");
    expect(gguf::computeTensorByteSize(gguf::TensorType::IQ3_XXS, dims) == gguf::iq3XxsBlockBytes, "IQ3_XXS size");
    expect(gguf::computeTensorByteSize(gguf::TensorType::IQ3_S, dims) == gguf::iq3SBlockBytes, "IQ3_S size");
    expect(gguf::computeTensorByteSize(gguf::TensorType::IQ1_M, dims) == gguf::iq1MBlockBytes, "IQ1_M size");

    std::array<float, gguf::superBlockElements> out {};
    const std::uint16_t oneF16 = gguf::float32ToFp16(1.0F);

    gguf::BlockIQ2XXS iq2xxs { .d = oneF16 };
    gguf::dequantizeIQ2XXS(iq2xxs, out);
    // Code 0 is all 8s, scale = 1.0 * 0.5 * 0.25 = 0.125 -> 1.0
    expect(std::fabs(out[0] - 1.0F) < 1e-5F && std::fabs(out[255] - 1.0F) < 1e-5F, "IQ2_XXS zero block");

    gguf::BlockIQ2XS iq2xs { .d = oneF16 };
    gguf::dequantizeIQ2XS(iq2xs, out);
    expect(std::fabs(out[0] - 1.0F) < 1e-5F && std::fabs(out[255] - 1.0F) < 1e-5F, "IQ2_XS zero block");

    gguf::BlockIQ2S iq2s { .d = oneF16 };
    gguf::dequantizeIQ2S(iq2s, out);
    expect(std::fabs(out[0] - 1.0F) < 1e-5F && std::fabs(out[255] - 1.0F) < 1e-5F, "IQ2_S zero block");

    gguf::BlockIQ3XXS iq3xxs { .d = oneF16 };
    gguf::dequantizeIQ3XXS(iq3xxs, out);
    // Code 0 is all 4s, scale = 1.0 * 0.5 * 0.5 = 0.25 -> 1.0
    expect(std::fabs(out[0] - 1.0F) < 1e-5F && std::fabs(out[255] - 1.0F) < 1e-5F, "IQ3_XXS zero block");

    gguf::BlockIQ3S iq3s { .d = oneF16 };
    gguf::dequantizeIQ3S(iq3s, out);
    // Code 0 is all 1s, scale = 1.0 * (1 + 0) = 1.0 -> 1.0
    expect(std::fabs(out[0] - 1.0F) < 1e-5F && std::fabs(out[255] - 1.0F) < 1e-5F, "IQ3_S zero block");

    gguf::BlockIQ1M iq1m {};
    const std::uint16_t sc0 = static_cast<std::uint16_t>((oneF16 & 0x000FU) << 12U);
    const std::uint16_t sc1 = static_cast<std::uint16_t>((oneF16 & 0x00F0U) << 8U);
    const std::uint16_t sc2 = static_cast<std::uint16_t>((oneF16 & 0x0F00U) << 4U);
    const std::uint16_t sc3 = static_cast<std::uint16_t>(oneF16 & 0xF000U);
    const std::array<std::uint16_t, 4> scWords { sc0, sc1, sc2, sc3 };
    std::memcpy(iq1m.scales, scWords.data(), sizeof(scWords));
    gguf::dequantizeIQ1M(iq1m, out);
    // Code 0 is all -1s, delta = +0.125, dl = 1.0 -> -0.875
    expect(std::fabs(out[0] + 0.875F) < 1e-5F && std::fabs(out[255] + 0.875F) < 1e-5F, "IQ1_M zero block");
}

} // namespace

TEST(GgufTest, ValidSyntheticGguf)
{
    testValidSyntheticGguf();
}

TEST(GgufTest, Sub4BitIqDequant)
{
    testSub4BitIqDequant();
}

TEST(GgufTest, ParseErrors)
{
    testParseErrors();
}

TEST(GgufTest, QuantDequantization)
{
    testQuantDequantization();
}

TEST(GgufTest, ShardedModelLoading)
{
    testShardedModelLoading();
}

TEST(GgufTest, MappedFileRoundTrip)
{
    testMappedFileRoundTrip();
}

TEST(GgufTest, PioneerModelSmokeIfPresent)
{
    testPioneerModelSmokeIfPresent();
}

TEST(GgufTest, RejectsEmbeddedNulPathAndEmptyPath)
{
    EXPECT_FALSE(gguf::MappedFile::openReadOnly(std::string_view("/tmp/a\0b", 8U)).has_value());
    EXPECT_FALSE(gguf::MappedFile::openReadOnly("").has_value());
}
