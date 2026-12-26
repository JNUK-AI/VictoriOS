// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-005.
#include "generic/QuantKernels.hpp"

#include "gguf/Quant.hpp"
#include "gguf/Types.hpp"

#include <array>
#include <cmath>
#include <cstring>

namespace generic {

namespace {

/// @brief Reads a `float` safely via `std::memcpy`.
/// @param[in] buf Backing byte vector.
/// @param[in] index Float element index.
/// @return Decoded float value.
/// @throws None (noexcept).
/// @satisfies COMP-002-03
[[nodiscard]] inline float readFloat(const std::vector<std::byte>& buf, std::size_t index) noexcept
{
    float value = 0.0F;
    std::memcpy(&value, buf.data() + index * sizeof(float), sizeof(float));
    return value;
}

/// @brief Writes a `float` safely via `std::memcpy`.
/// @param[in,out] buf Backing byte vector.
/// @param[in] index Float element index.
/// @param[in] value Value to store.
/// @throws None (noexcept).
/// @satisfies COMP-002-03
inline void writeFloat(std::vector<std::byte>& buf, std::size_t index, float value) noexcept
{
    std::memcpy(buf.data() + index * sizeof(float), &value, sizeof(float));
}

} // namespace

/// @satisfies COMP-002-03
void matVecF32(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept
{
    for (std::size_t r = 0; r < rows; ++r) {
        const std::size_t rowBase = r * cols;
        double acc                = 0.0;
        for (std::size_t c = 0; c < cols; ++c)
            acc += static_cast<double>(readFloat(weights, rowBase + c)) * static_cast<double>(readFloat(vec, c));
        writeFloat(dst, r, static_cast<float>(acc));
    }
}

/// @satisfies COMP-002-03
void matVecQ4K(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::size_t rowBytes     = blocksPerRow * gguf::q4KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        double acc              = 0.0;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ4K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q4KBlockBytes, sizeof(blk));
            gguf::dequantizeQ4K(blk, deq);
            const std::size_t base = b * gguf::superBlockElements;
            for (std::size_t i = 0; i < gguf::superBlockElements; ++i)
                acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(vec, base + i));
        }
        writeFloat(dst, r, static_cast<float>(acc));
    }
}

/// @satisfies COMP-002-03
void matVecQ5K(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::size_t rowBytes     = blocksPerRow * gguf::q5KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        double acc              = 0.0;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ5K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q5KBlockBytes, sizeof(blk));
            gguf::dequantizeQ5K(blk, deq);
            const std::size_t base = b * gguf::superBlockElements;
            for (std::size_t i = 0; i < gguf::superBlockElements; ++i)
                acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(vec, base + i));
        }
        writeFloat(dst, r, static_cast<float>(acc));
    }
}

/// @satisfies COMP-002-03
void matVecQ6K(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::size_t rowBytes     = blocksPerRow * gguf::q6KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        double acc              = 0.0;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ6K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q6KBlockBytes, sizeof(blk));
            gguf::dequantizeQ6K(blk, deq);
            const std::size_t base = b * gguf::superBlockElements;
            for (std::size_t i = 0; i < gguf::superBlockElements; ++i)
                acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(vec, base + i));
        }
        writeFloat(dst, r, static_cast<float>(acc));
    }
}

/// @satisfies COMP-002-03
void matVecQ80(std::vector<std::byte>& dst, const std::vector<std::byte>& weights, const std::vector<std::byte>& vec,
    std::size_t rows, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::q80BlockElements;
    const std::size_t rowBytes     = blocksPerRow * gguf::q80BlockBytes;
    std::array<float, gguf::q80BlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        double acc              = 0.0;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ80 blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q80BlockBytes, sizeof(blk));
            gguf::dequantizeQ80(blk, deq);
            const std::size_t base = b * gguf::q80BlockElements;
            for (std::size_t i = 0; i < gguf::q80BlockElements; ++i)
                acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(vec, base + i));
        }
        writeFloat(dst, r, static_cast<float>(acc));
    }
}

/// @satisfies COMP-002-03
void matMatF32(const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    for (std::size_t t = 0; t < batch; ++t) {
        const std::size_t xBase = t * cols;
        const std::size_t dBase = t * rows;
        for (std::size_t r = 0; r < rows; ++r) {
            const std::size_t rowBase = r * cols;
            double acc                = 0.0;
            for (std::size_t c = 0; c < cols; ++c)
                acc += static_cast<double>(readFloat(weights, rowBase + c))
                    * static_cast<double>(readFloat(x, xBase + c));
            writeFloat(dst, dBase + r, static_cast<float>(acc));
        }
    }
}

/// @satisfies COMP-002-03
void matMatQ4K(const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    const std::size_t blocksPerRow        = cols / gguf::superBlockElements;
    const std::size_t rowBytes            = blocksPerRow * gguf::q4KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        for (std::size_t t = 0; t < batch; ++t)
            writeFloat(dst, t * rows + r, 0.0F);
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ4K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q4KBlockBytes, sizeof(blk));
            gguf::dequantizeQ4K(blk, deq);
            const std::size_t colOff = b * gguf::superBlockElements;
            for (std::size_t t = 0; t < batch; ++t) {
                double acc = readFloat(dst, t * rows + r);
                for (std::size_t i = 0; i < gguf::superBlockElements; ++i)
                    acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(x, t * cols + colOff + i));
                writeFloat(dst, t * rows + r, static_cast<float>(acc));
            }
        }
    }
}

/// @satisfies COMP-002-03
void matMatQ5K(const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    const std::size_t blocksPerRow        = cols / gguf::superBlockElements;
    const std::size_t rowBytes            = blocksPerRow * gguf::q5KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        for (std::size_t t = 0; t < batch; ++t)
            writeFloat(dst, t * rows + r, 0.0F);
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ5K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q5KBlockBytes, sizeof(blk));
            gguf::dequantizeQ5K(blk, deq);
            const std::size_t colOff = b * gguf::superBlockElements;
            for (std::size_t t = 0; t < batch; ++t) {
                double acc = readFloat(dst, t * rows + r);
                for (std::size_t i = 0; i < gguf::superBlockElements; ++i)
                    acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(x, t * cols + colOff + i));
                writeFloat(dst, t * rows + r, static_cast<float>(acc));
            }
        }
    }
}

/// @satisfies COMP-002-08
void matMatQ6K(const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    const std::size_t blocksPerRow        = cols / gguf::superBlockElements;
    const std::size_t rowBytes            = blocksPerRow * gguf::q6KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        for (std::size_t t = 0; t < batch; ++t)
            writeFloat(dst, t * rows + r, 0.0F);
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ6K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q6KBlockBytes, sizeof(blk));
            gguf::dequantizeQ6K(blk, deq);
            const std::size_t colOff = b * gguf::superBlockElements;
            for (std::size_t t = 0; t < batch; ++t) {
                double acc = readFloat(dst, t * rows + r);
                for (std::size_t i = 0; i < gguf::superBlockElements; ++i)
                    acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(x, t * cols + colOff + i));
                writeFloat(dst, t * rows + r, static_cast<float>(acc));
            }
        }
    }
}

/// @satisfies COMP-002-08
void matMatQ80(const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    const std::size_t blocksPerRow        = cols / gguf::q80BlockElements;
    const std::size_t rowBytes            = blocksPerRow * gguf::q80BlockBytes;
    std::array<float, gguf::q80BlockElements> deq {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* rowPtr = weights.data() + r * rowBytes;
        for (std::size_t t = 0; t < batch; ++t)
            writeFloat(dst, t * rows + r, 0.0F);
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ80 blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q80BlockBytes, sizeof(blk));
            gguf::dequantizeQ80(blk, deq);
            const std::size_t colOff = b * gguf::q80BlockElements;
            for (std::size_t t = 0; t < batch; ++t) {
                double acc = readFloat(dst, t * rows + r);
                for (std::size_t i = 0; i < gguf::q80BlockElements; ++i)
                    acc += static_cast<double>(deq[i]) * static_cast<double>(readFloat(x, t * cols + colOff + i));
                writeFloat(dst, t * rows + r, static_cast<float>(acc));
            }
        }
    }
}

/// @satisfies COMP-002-08
void fusedSwiGluQ4K(const ::generic::FusedSwiGluArgs& args) noexcept
{
    std::vector<std::byte>& dst               = args.dst;
    const std::vector<std::byte>& gateWeights = args.gateWeights;
    const std::vector<std::byte>& upWeights   = args.upWeights;
    const std::vector<std::byte>& vec         = args.vec;
    std::size_t rows                          = args.rows;
    std::size_t cols                          = args.cols;
    const std::size_t blocksPerRow            = cols / gguf::superBlockElements;
    const std::size_t rowBytes                = blocksPerRow * gguf::q4KBlockBytes;
    std::array<float, gguf::superBlockElements> dg {};
    std::array<float, gguf::superBlockElements> du {};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::byte* gp = gateWeights.data() + r * rowBytes;
        const std::byte* up = upWeights.data() + r * rowBytes;
        double accG         = 0.0;
        double accU         = 0.0;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ4K bg {};
            gguf::BlockQ4K bu {};
            std::memcpy(&bg, gp + b * gguf::q4KBlockBytes, sizeof(bg));
            std::memcpy(&bu, up + b * gguf::q4KBlockBytes, sizeof(bu));
            gguf::dequantizeQ4K(bg, dg);
            gguf::dequantizeQ4K(bu, du);
            const std::size_t base = b * gguf::superBlockElements;
            for (std::size_t i = 0; i < gguf::superBlockElements; ++i) {
                const double v = static_cast<double>(readFloat(vec, base + i));
                accG += static_cast<double>(dg[i]) * v;
                accU += static_cast<double>(du[i]) * v;
            }
        }
        const float g = static_cast<float>(accG);
        const float u = static_cast<float>(accU);
        writeFloat(dst, r, (g / (1.0F + std::exp(-g))) * u);
    }
}

/// @satisfies COMP-002-08
void embeddingLookupF32(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept
{
    const std::size_t rowBytes = cols * sizeof(float);
    std::memcpy(dst.data(), emb.data() + tokenId * rowBytes, rowBytes);
}

/// @satisfies COMP-002-08
void embeddingLookupQ4K(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::byte* rowPtr        = emb.data() + tokenId * blocksPerRow * gguf::q4KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t b = 0; b < blocksPerRow; ++b) {
        gguf::BlockQ4K blk {};
        std::memcpy(&blk, rowPtr + b * gguf::q4KBlockBytes, sizeof(blk));
        gguf::dequantizeQ4K(blk, deq);
        std::memcpy(dst.data() + b * gguf::superBlockElements * sizeof(float), deq.data(),
            gguf::superBlockElements * sizeof(float));
    }
}

/// @satisfies COMP-002-08
void embeddingLookupQ5K(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::byte* rowPtr        = emb.data() + tokenId * blocksPerRow * gguf::q5KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t b = 0; b < blocksPerRow; ++b) {
        gguf::BlockQ5K blk {};
        std::memcpy(&blk, rowPtr + b * gguf::q5KBlockBytes, sizeof(blk));
        gguf::dequantizeQ5K(blk, deq);
        std::memcpy(dst.data() + b * gguf::superBlockElements * sizeof(float), deq.data(),
            gguf::superBlockElements * sizeof(float));
    }
}

/// @satisfies COMP-002-08
void embeddingLookupQ6K(
    std::vector<std::byte>& dst, const std::vector<std::byte>& emb, std::size_t tokenId, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::byte* rowPtr        = emb.data() + tokenId * blocksPerRow * gguf::q6KBlockBytes;
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t b = 0; b < blocksPerRow; ++b) {
        gguf::BlockQ6K blk {};
        std::memcpy(&blk, rowPtr + b * gguf::q6KBlockBytes, sizeof(blk));
        gguf::dequantizeQ6K(blk, deq);
        std::memcpy(dst.data() + b * gguf::superBlockElements * sizeof(float), deq.data(),
            gguf::superBlockElements * sizeof(float));
    }
}

/// @satisfies COMP-002-08
void embeddingLookupBatchF32(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept
{
    const std::size_t rowBytes = cols * sizeof(float);
    for (std::size_t t = 0; t < tokenIds.size(); ++t)
        std::memcpy(dst.data() + t * rowBytes, emb.data() + static_cast<std::size_t>(tokenIds[t]) * rowBytes, rowBytes);
}

/// @satisfies COMP-002-08
void embeddingLookupBatchQ4K(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::size_t srcRowBytes  = blocksPerRow * gguf::q4KBlockBytes;
    const std::size_t dstRowBytes  = cols * sizeof(float);
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t t = 0; t < tokenIds.size(); ++t) {
        const std::byte* rowPtr = emb.data() + static_cast<std::size_t>(tokenIds[t]) * srcRowBytes;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ4K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q4KBlockBytes, sizeof(blk));
            gguf::dequantizeQ4K(blk, deq);
            std::memcpy(dst.data() + t * dstRowBytes + b * gguf::superBlockElements * sizeof(float), deq.data(),
                gguf::superBlockElements * sizeof(float));
        }
    }
}

/// @satisfies COMP-002-08
void embeddingLookupBatchQ5K(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::size_t srcRowBytes  = blocksPerRow * gguf::q5KBlockBytes;
    const std::size_t dstRowBytes  = cols * sizeof(float);
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t t = 0; t < tokenIds.size(); ++t) {
        const std::byte* rowPtr = emb.data() + static_cast<std::size_t>(tokenIds[t]) * srcRowBytes;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ5K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q5KBlockBytes, sizeof(blk));
            gguf::dequantizeQ5K(blk, deq);
            std::memcpy(dst.data() + t * dstRowBytes + b * gguf::superBlockElements * sizeof(float), deq.data(),
                gguf::superBlockElements * sizeof(float));
        }
    }
}

/// @satisfies COMP-002-09
void embeddingLookupBatchQ6K(std::vector<std::byte>& dst, const std::vector<std::byte>& emb,
    std::span<const std::uint32_t> tokenIds, std::size_t cols) noexcept
{
    const std::size_t blocksPerRow = cols / gguf::superBlockElements;
    const std::size_t srcRowBytes  = blocksPerRow * gguf::q6KBlockBytes;
    const std::size_t dstRowBytes  = cols * sizeof(float);
    std::array<float, gguf::superBlockElements> deq {};
    for (std::size_t t = 0; t < tokenIds.size(); ++t) {
        const std::byte* rowPtr = emb.data() + static_cast<std::size_t>(tokenIds[t]) * srcRowBytes;
        for (std::size_t b = 0; b < blocksPerRow; ++b) {
            gguf::BlockQ6K blk {};
            std::memcpy(&blk, rowPtr + b * gguf::q6KBlockBytes, sizeof(blk));
            gguf::dequantizeQ6K(blk, deq);
            std::memcpy(dst.data() + t * dstRowBytes + b * gguf::superBlockElements * sizeof(float), deq.data(),
                gguf::superBlockElements * sizeof(float));
        }
    }
}

} // namespace generic
