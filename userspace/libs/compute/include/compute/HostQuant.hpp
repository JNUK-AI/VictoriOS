#pragma once

// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011, REQ-019 / COMP-002, COMP-005.
#include "gguf/Types.hpp"

#include <cstddef>

namespace compute {

/// @brief Computes a fused host dot product between an encoded GGUF row and an FP32 vector (`REQ-008`, `REQ-019`,
/// `COMP-002`, `COMP-005`).
/// @details Dispatches to runtime-CPUID-gated AMD Zen 3 AVX2+FMA3+F16C kernels when available
///          for `Q4_K`, `Q5_K`, `Q6_K`, `Q8_0`, `IQ4_XS`, and `F32`, and falls back to portable
///          scalar decoding for `F16`, `BF16`, or non-Zen-3 hosts. Avoids allocating temporary
///          dequantized weight buffers on the Mixture-of-Experts hot path.
/// @param[in] src Pointer to encoded row bytes in host memory (for example, zero-copy `mmap` GGUF shard).
/// @param[in] type GGUF tensor quantization/element format.
/// @param[in] vec Pointer to input FP32 activation vector (`cols` elements).
/// @param[in] cols Inner dimension length (must be a multiple of the block size for quantized types).
/// @return Dot product scalar (`0.0F` when `type` is unsupported).
/// @throws None (noexcept).
[[nodiscard]] float dotQuantizedRow(
    const std::byte* src, gguf::TensorType type, const float* vec, std::size_t cols) noexcept;

} // namespace compute
