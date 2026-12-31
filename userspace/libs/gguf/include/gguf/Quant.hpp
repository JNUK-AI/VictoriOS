#pragma once

#include "gguf/Types.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace gguf {

/// @brief Binary layout of a 32-element `Q4_0` block (`GGUF v3`, `REQ-009`, `GGUF-003`).
/// @details Total size is strictly 18 bytes with zero padding (`2 + 16`). Used for compact
///          4-bit prefix state caching (`PrefixCachePrecision::Q4_0`).
/// @satisfies GGUF-003-01
struct BlockQ40 {
    std::uint16_t d { 0 }; ///< FP16 block scale factor.
    std::uint8_t qs[16] {}; ///< Packed unsigned 4-bit weights offset by `+8` (2 weights per byte).
};

static_assert(sizeof(BlockQ40) == q40BlockBytes, "BlockQ40 must be exactly 18 bytes");

/// @brief Binary layout of a 64-element `Q2_0` block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @details Total size is strictly 18 bytes with zero padding (`2 + 16`). Consecutive elements
///          pack 4 per byte least-significant-bit first with signed offset `-1` (`0->-d, 1->0, 2->+d, 3->+2d`).
/// @satisfies GGUF-003-04
struct BlockQ20 {
    std::uint16_t d { 0 }; ///< FP16 block scale factor.
    std::uint8_t
        qs[q20BlockElements / 4] {}; ///< Packed unsigned 2-bit codes (4 weights per byte, least-significant-bit first).
};

static_assert(sizeof(BlockQ20) == q20BlockBytes, "BlockQ20 must be exactly 18 bytes");

/// @brief Binary layout of a 32-element `Q8_0` block (`GGUF v3`, `REQ-009`, `GGUF-003`).
/// @details Total size is strictly 34 bytes with zero padding (`2 + 32`). Used by `Qwen3.5-4B`
///          MTP projection `blk.32.nextn.eh_proj.weight`.
/// @satisfies GGUF-003-01
struct BlockQ80 {
    std::uint16_t d { 0 }; ///< FP16 block scale factor.
    std::int8_t qs[32] {}; ///< Signed 8-bit quantized weights.
};

static_assert(sizeof(BlockQ80) == q80BlockBytes, "BlockQ80 must be exactly 34 bytes");

/// @brief Binary layout of a 256-element `Q4_K` super-block (`GGUF v3`, `REQ-009`, `GGUF-003`).
/// @details Total size is strictly 144 bytes with zero padding (`2 + 2 + 12 + 128`).
/// @satisfies GGUF-003-01
struct BlockQ4K {
    std::uint16_t d { 0 }; ///< FP16 super-block scale for quantized scales.
    std::uint16_t dmin { 0 }; ///< FP16 super-block scale for quantized mins.
    std::uint8_t scales[12] {}; ///< Packed 6-bit sub-block scales and minimums (8 sub-blocks).
    std::uint8_t qs[128] {}; ///< Packed 4-bit quantized weights (2 weights per byte).
};

static_assert(sizeof(BlockQ4K) == q4KBlockBytes, "BlockQ4K must be exactly 144 bytes");

/// @brief Binary layout of a 256-element `Q5_K` super-block (`GGUF v3`, `REQ-009`, `GGUF-003`).
/// @details Total size is strictly 176 bytes with zero padding (`2 + 2 + 12 + 32 + 128`).
/// @satisfies GGUF-003-01
struct BlockQ5K {
    std::uint16_t d { 0 }; ///< FP16 super-block scale for quantized scales.
    std::uint16_t dmin { 0 }; ///< FP16 super-block scale for quantized mins.
    std::uint8_t scales[12] {}; ///< Packed 6-bit sub-block scales and minimums (8 sub-blocks).
    std::uint8_t qh[32] {}; ///< High bit (bit 4) of each 5-bit quantized weight.
    std::uint8_t qs[128] {}; ///< Lower 4 bits of each 5-bit quantized weight (2 weights per byte).
};

static_assert(sizeof(BlockQ5K) == q5KBlockBytes, "BlockQ5K must be exactly 176 bytes");

/// @brief Binary layout of a 256-element `Q6_K` super-block (`GGUF v3`, `REQ-009`, `GGUF-003`).
/// @details Total size is strictly 210 bytes with zero padding (`128 + 64 + 16 + 2`).
/// @satisfies GGUF-003-01
struct BlockQ6K {
    std::uint8_t ql[128] {}; ///< Lower 4 bits of each 6-bit quantized weight.
    std::uint8_t qh[64] {}; ///< Upper 2 bits of each 6-bit quantized weight.
    std::int8_t scales[16] {}; ///< Signed 8-bit scales (1 per 16-element sub-block).
    std::uint16_t d { 0 }; ///< FP16 super-block scale.
};

static_assert(sizeof(BlockQ6K) == q6KBlockBytes, "BlockQ6K must be exactly 210 bytes");

/// @brief Canonical GGML non-linear 4-bit codebook shared by `IQ4_NL` and `IQ4_XS` (`GGUF v3`, `REQ-019`, `GGUF-003`).
inline constexpr std::array<std::int8_t, 16> iq4NlValues { -127, -104, -83, -65, -49, -35, -22, -10, 1, 13, 25, 38, 53,
    69, 89, 113 };

/// @brief Binary layout of a 32-element `IQ4_NL` non-linear block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @details Total size is strictly 18 bytes with zero padding (`2 + 16`). Used by `Qwen4-35B-A3B`
///          shard-2 `per_layer_token_embd.weight`.
/// @satisfies GGUF-003-01
struct BlockIQ4NL {
    std::uint16_t d { 0 }; ///< FP16 block scale factor.
    std::uint8_t qs[16] {}; ///< Packed 4-bit indices into `iq4NlValues` (low nibble = first 16, high nibble = last 16).
};

static_assert(sizeof(BlockIQ4NL) == iq4NlBlockBytes, "BlockIQ4NL must be exactly 18 bytes");

/// @brief Binary layout of a 256-element `IQ4_XS` non-linear super-block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @details Total size is strictly 136 bytes with zero padding (`2 + 2 + 4 + 128`). Used by `Qwen4-35B-A3B`
///          MoE `ffn_gate_exps` and `ffn_up_exps` tensors.
/// @satisfies GGUF-003-01
struct BlockIQ4XS {
    std::uint16_t d { 0 }; ///< FP16 super-block scale factor.
    std::uint16_t scalesH { 0 }; ///< Upper 2 bits of each 6-bit sub-block scale (8 sub-blocks).
    std::uint8_t scalesL[4] {}; ///< Lower 4 bits of each 6-bit sub-block scale (2 per byte).
    std::uint8_t qs[128] {}; ///< Packed 4-bit indices into `iq4NlValues` across 8 sub-blocks of 32 weights.
};

static_assert(sizeof(BlockIQ4XS) == iq4XsBlockBytes, "BlockIQ4XS must be exactly 136 bytes");

/// @brief Binary layout of a 256-element `IQ2_XXS` super-block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @satisfies GGUF-003-01
struct BlockIQ2XXS {
    std::uint16_t d { 0 }; ///< FP16 super-block scale factor.
    std::uint16_t qs[32] {}; ///< Packed lattice indices, signs, and sub-block scales.
};

static_assert(sizeof(BlockIQ2XXS) == iq2XxsBlockBytes, "BlockIQ2XXS must be exactly 66 bytes");

/// @brief Binary layout of a 256-element `IQ2_XS` super-block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @satisfies GGUF-003-01
struct BlockIQ2XS {
    std::uint16_t d { 0 }; ///< FP16 super-block scale factor.
    std::uint16_t qs[32] {}; ///< Packed 9-bit lattice indices and 7-bit sign indices.
    std::uint8_t scales[8] {}; ///< Packed 4-bit sub-block scales (2 per 32-element group).
};

static_assert(sizeof(BlockIQ2XS) == iq2XsBlockBytes, "BlockIQ2XS must be exactly 74 bytes");

/// @brief Binary layout of a 256-element `IQ2_S` super-block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @satisfies GGUF-003-01
struct BlockIQ2S {
    std::uint16_t d { 0 }; ///< FP16 super-block scale factor.
    std::uint8_t qs[64] {}; ///< Low 8-bit lattice indices (`[0..31]`) and raw sign masks (`[32..63]`).
    std::uint8_t qh[8] {}; ///< High 2 bits of each 10-bit lattice index.
    std::uint8_t scales[8] {}; ///< Packed 4-bit sub-block scales (2 per 32-element group).
};

static_assert(sizeof(BlockIQ2S) == iq2SBlockBytes, "BlockIQ2S must be exactly 82 bytes");

/// @brief Binary layout of a 256-element `IQ3_XXS` super-block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @satisfies GGUF-003-04
struct BlockIQ3XXS {
    std::uint16_t d { 0 }; ///< FP16 super-block scale factor.
    std::uint8_t qs[96] {}; ///< 8-bit lattice indices (`[0..63]`) and packed signs/scales (`[64..95]`).
};

static_assert(sizeof(BlockIQ3XXS) == iq3XxsBlockBytes, "BlockIQ3XXS must be exactly 98 bytes");

/// @brief Binary layout of a 256-element `IQ3_S` super-block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @satisfies GGUF-003-04
struct BlockIQ3S {
    std::uint16_t d { 0 }; ///< FP16 super-block scale factor.
    std::uint8_t qs[64] {}; ///< Low 8 bits of each 9-bit lattice index.
    std::uint8_t qh[8] {}; ///< High 1 bit of each 9-bit lattice index.
    std::uint8_t signs[32] {}; ///< Raw 8-bit sign masks.
    std::uint8_t scales[4] {}; ///< Packed 4-bit sub-block scales.
};

static_assert(sizeof(BlockIQ3S) == iq3SBlockBytes, "BlockIQ3S must be exactly 110 bytes");

/// @brief Binary layout of a 256-element `IQ1_M` super-block (`GGUF v3`, `REQ-019`, `GGUF-003`).
/// @satisfies GGUF-003-04
struct BlockIQ1M {
    std::uint8_t qs[32] {}; ///< Low 8 bits of each 11-bit ternary lattice index.
    std::uint8_t qh[16] {}; ///< High 3 bits and delta sign bit per pair of 8 weights.
    std::uint8_t scales[8] {}; ///< Packed 3-bit sub-block scales and 16-bit FP16 super-scale nibbles.
};

static_assert(sizeof(BlockIQ1M) == iq1MBlockBytes, "BlockIQ1M must be exactly 56 bytes");

/// @brief Converts an IEEE bfloat16 bit pattern to IEEE-754 binary32 (`REQ-019`, `GGUF-003`).
/// @param[in] bits Raw little-endian 16-bit bfloat16 bit pattern.
/// @return Equivalent 32-bit `float`.
/// @throws None (noexcept).
[[nodiscard]] float bf16ToFloat32(std::uint16_t bits) noexcept;

/// @brief Converts an IEEE-754 binary16 bit pattern to IEEE-754 binary32 (`REQ-009`, `GGUF-003`).
/// @details Pure C++23 bit-level conversion handling zero, subnormal, normal, infinity, and NaN.
/// @param[in] bits Raw little-endian 16-bit half-precision bit pattern.
/// @return Equivalent 32-bit `float`.
/// @throws None (noexcept).
[[nodiscard]] float fp16ToFloat32(std::uint16_t bits) noexcept;

/// @brief Converts an IEEE-754 binary32 float to IEEE-754 binary16 with round-to-nearest-even (`REQ-009`, `GGUF-003`).
/// @details Handles signed zero, subnormal numbers, normal rounding, overflow to infinity, and NaN.
/// @param[in] value Input 32-bit `float`.
/// @return Equivalent little-endian 16-bit half-precision bit pattern.
/// @throws None (noexcept).
[[nodiscard]] std::uint16_t float32ToFp16(float value) noexcept;

/// @brief Quantizes 32 floats into one `Q4_0` block (`REQ-009`, `GGUF-003`).
/// @details Matches the canonical GGML `quantize_row_q4_0_ref` signed max-abs scaling
///          (`d = maxVal / -8.0F`) with clamped `[0, 15]` nibble packing.
/// @param[in] input Input span of exactly `32` finite floats.
/// @param[out] block Output 18-byte `Q4_0` block.
/// @throws None (noexcept).
void quantizeQ40(std::span<const float, q40BlockElements> input, BlockQ40& block) noexcept;

/// @brief Dequantizes one 32-element `Q4_0` block into `float` values (`REQ-009`, `GGUF-003`).
/// @details Matches the canonical GGML `dequantize_row_q4_0` formula: `output[i] = fp16(d) * (q_i - 8)`.
/// @param[in] block Input 18-byte `Q4_0` block.
/// @param[out] output Output span receiving exactly `32` dequantized floats.
/// @throws None (noexcept).
void dequantizeQ40(const BlockQ40& block, std::span<float, q40BlockElements> output) noexcept;

/// @brief Dequantises one 64-element `Q2_0` block into `float` values (`REQ-019`, `GGUF-003`).
/// @details Matches GGML `dequantize_row_q2_0`: `output[j] = fp16(d) * (q_j - 1)` for 2-bit code `q_j`.
/// @param[in] block Input 18-byte `Q2_0` block.
/// @param[out] output Output span receiving exactly `64` dequantised floats.
/// @throws None (noexcept).
void dequantizeQ20(const BlockQ20& block, std::span<float, q20BlockElements> output) noexcept;

/// @brief Quantizes 32 floats into one `Q8_0` block (`REQ-009`, `GGUF-003`).
/// @details Matches the canonical GGML `quantize_row_q8_0_ref` symmetric scaling
///          (`d = amax / 127.0F`) with clamped `[-127, 127]` rounding.
/// @param[in] input Input span of exactly `32` finite floats.
/// @param[out] block Output 34-byte `Q8_0` block.
/// @throws None (noexcept).
void quantizeQ80(std::span<const float, q80BlockElements> input, BlockQ80& block) noexcept;

/// @brief Dequantizes one 32-element `Q8_0` block into `float` values (`REQ-009`, `GGUF-003`).
/// @details Matches the canonical GGML `dequantize_row_q8_0` formula: `output[i] = fp16(d) * qs[i]`.
/// @param[in] block Input 34-byte `Q8_0` block.
/// @param[out] output Output span receiving exactly `32` dequantized floats.
/// @throws None (noexcept).
void dequantizeQ80(const BlockQ80& block, std::span<float, q80BlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `Q4_K` super-block into `float` values (`REQ-009`, `GGUF-003`).
/// @details Matches the canonical GGML `dequantize_row_q4_K` formula using 8 sub-blocks of 32 weights.
/// @param[in] block Input 144-byte `Q4_K` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeQ4K(const BlockQ4K& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `Q5_K` super-block into `float` values (`REQ-009`, `GGUF-003`).
/// @details Matches the canonical GGML `dequantize_row_q5_K` formula using 8 sub-blocks of 32 weights.
/// @param[in] block Input 176-byte `Q5_K` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeQ5K(const BlockQ5K& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `Q6_K` super-block into `float` values (`REQ-009`, `GGUF-003`).
/// @details Matches the canonical GGML `dequantize_row_q6_K` formula using 16 sub-blocks of 16 weights.
/// @param[in] block Input 210-byte `Q6_K` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeQ6K(const BlockQ6K& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 32-element `IQ4_NL` block into `float` values (`REQ-019`, `GGUF-003`).
/// @details Matches GGML `dequantize_row_iq4_nl`: `output[j] = fp16(d) * iq4NlValues[qs[j] & 0xF]`
///          and `output[j + 16] = fp16(d) * iq4NlValues[qs[j] >> 4]`.
/// @param[in] block Input 18-byte `IQ4_NL` block.
/// @param[out] output Output span receiving exactly `32` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ4NL(const BlockIQ4NL& block, std::span<float, iq4NlBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `IQ4_XS` super-block into `float` values (`REQ-019`, `GGUF-003`).
/// @details Matches GGML `dequantize_row_iq4_xs` across 8 sub-blocks of 32 weights with signed `-32`
///          6-bit sub-block scales.
/// @param[in] block Input 136-byte `IQ4_XS` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ4XS(const BlockIQ4XS& block, std::span<float, iq4XsBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `IQ2_XXS` super-block into `float` values (`REQ-019`, `GGUF-003`).
/// @param[in] block Input 66-byte `IQ2_XXS` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ2XXS(const BlockIQ2XXS& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `IQ2_XS` super-block into `float` values (`REQ-019`, `GGUF-003`).
/// @param[in] block Input 74-byte `IQ2_XS` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ2XS(const BlockIQ2XS& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `IQ2_S` super-block into `float` values (`REQ-019`, `GGUF-003`).
/// @param[in] block Input 82-byte `IQ2_S` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ2S(const BlockIQ2S& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `IQ3_XXS` super-block into `float` values (`REQ-019`, `GGUF-003`).
/// @param[in] block Input 98-byte `IQ3_XXS` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ3XXS(const BlockIQ3XXS& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `IQ3_S` super-block into `float` values (`REQ-019`, `GGUF-003`).
/// @param[in] block Input 110-byte `IQ3_S` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ3S(const BlockIQ3S& block, std::span<float, superBlockElements> output) noexcept;

/// @brief Dequantizes one 256-element `IQ1_M` super-block into `float` values (`REQ-019`, `GGUF-003`).
/// @param[in] block Input 56-byte `IQ1_M` super-block.
/// @param[out] output Output span receiving exactly `256` dequantized floats.
/// @throws None (noexcept).
void dequantizeIQ1M(const BlockIQ1M& block, std::span<float, superBlockElements> output) noexcept;

} // namespace gguf
