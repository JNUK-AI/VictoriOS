// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "generic/CoreKernels.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace generic {

namespace {

/// @brief Reads a `float` safely via `std::memcpy`.
/// @param[in] buf Backing byte vector.
/// @param[in] index Float element index.
/// @return Decoded float value.
/// @throws None (noexcept).
/// @satisfies COMP-003-02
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
/// @satisfies COMP-003-02
inline void writeFloat(std::vector<std::byte>& buf, std::size_t index, float value) noexcept
{
    std::memcpy(buf.data() + index * sizeof(float), &value, sizeof(float));
}

/// @brief Computes causal GQA attention for a single query head.
/// @param[in] args GQA buffer and shape arguments.
/// @param[in] qBase Starting float index of the query head.
/// @param[in] kvh KV head index.
/// @param[in] seqLen Active causal sequence length.
/// @param[in,out] scores Scratch score vector of at least `seqLen` entries.
/// @throws None (noexcept).
/// @satisfies COMP-003-02
void gqaAttentionHead(const ::generic::GqaArgs& args, std::size_t qBase, std::size_t kvh, std::size_t seqLen,
    std::vector<float>& scores) noexcept
{
    const std::size_t kvDim = args.numKVHeads * args.headDim;
    float maxScore          = -std::numeric_limits<float>::infinity();
    for (std::size_t s = 0; s < seqLen; ++s) {
        const std::size_t kvBase = s * kvDim + kvh * args.headDim;
        double dot               = 0.0;
        for (std::size_t d = 0; d < args.headDim; ++d) {
            dot += static_cast<double>(readFloat(args.q, qBase + d))
                * static_cast<double>(readFloat(args.kCache, kvBase + d));
        }
        const float sc = static_cast<float>(dot) * args.scale;
        scores[s]      = sc;
        if (sc > maxScore) {
            maxScore = sc;
        }
    }
    double denom = 0.0;
    for (std::size_t s = 0; s < seqLen; ++s) {
        const double w = std::exp(static_cast<double>(scores[s] - maxScore));
        scores[s]      = static_cast<float>(w);
        denom += w;
    }
    const double inv = denom > 0.0 ? (1.0 / denom) : 0.0;
    for (std::size_t d = 0; d < args.headDim; ++d) {
        double acc = 0.0;
        for (std::size_t s = 0; s < seqLen; ++s) {
            const std::size_t vBase = s * kvDim + kvh * args.headDim;
            acc += static_cast<double>(scores[s]) * static_cast<double>(readFloat(args.vCache, vBase + d));
        }
        writeFloat(args.out, qBase + d, static_cast<float>(acc * inv));
    }
}

} // namespace

/// @satisfies COMP-003-02
void add(std::vector<std::byte>& dst, const std::vector<std::byte>& a, const std::vector<std::byte>& b,
    std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; ++i)
        writeFloat(dst, i, readFloat(a, i) + readFloat(b, i));
}

/// @satisfies COMP-003-02
void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept
{
    double sumSq = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double v = static_cast<double>(readFloat(x, i));
        sumSq += v * v;
    }
    const double invRms = 1.0 / std::sqrt(sumSq / static_cast<double>(count) + static_cast<double>(eps));
    for (std::size_t i = 0; i < count; ++i)
        writeFloat(dst, i,
            static_cast<float>(
                static_cast<double>(readFloat(x, i)) * invRms * static_cast<double>(readFloat(weight, i))));
}

/// @satisfies COMP-003-02
void rmsNormBatch(const ::generic::RmsNormBatchArgs& args) noexcept
{
    std::vector<std::byte>& dst          = args.dst;
    const std::vector<std::byte>& x      = args.x;
    const std::vector<std::byte>& weight = args.weight;
    std::size_t count                    = args.count;
    float eps                            = args.eps;
    std::size_t batch                    = args.batch;
    for (std::size_t t = 0; t < batch; ++t) {
        const std::size_t base = t * count;
        double sumSq           = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            const double v = static_cast<double>(readFloat(x, base + i));
            sumSq += v * v;
        }
        const double invRms = 1.0 / std::sqrt(sumSq / static_cast<double>(count) + static_cast<double>(eps));
        for (std::size_t i = 0; i < count; ++i)
            writeFloat(dst, base + i,
                static_cast<float>(
                    static_cast<double>(readFloat(x, base + i)) * invRms * static_cast<double>(readFloat(weight, i))));
    }
}

/// @satisfies COMP-003-02
void siluMul(std::vector<std::byte>& dst, const std::vector<std::byte>& gate, const std::vector<std::byte>& up,
    std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; ++i) {
        const float g    = readFloat(gate, i);
        const float silu = g / (1.0F + std::exp(-g));
        writeFloat(dst, i, silu * readFloat(up, i));
    }
}

/// @satisfies COMP-003-02
void softmax(std::vector<std::byte>& dst, const std::vector<std::byte>& x, std::size_t count) noexcept
{
    float maxVal = readFloat(x, 0);
    for (std::size_t i = 1; i < count; ++i) {
        const float v = readFloat(x, i);
        if (v > maxVal)
            maxVal = v;
    }
    double denom = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double e = std::exp(static_cast<double>(readFloat(x, i) - maxVal));
        writeFloat(dst, i, static_cast<float>(e));
        denom += e;
    }
    const double inv = 1.0 / denom;
    for (std::size_t i = 0; i < count; ++i)
        writeFloat(dst, i, static_cast<float>(static_cast<double>(readFloat(dst, i)) * inv));
}

/// @satisfies COMP-003-02
void rope(const ::generic::RopeArgs& args) noexcept
{
    std::vector<std::byte>& dst       = args.dst;
    const std::vector<std::byte>& src = args.src;
    std::size_t numHeads              = args.numHeads;
    std::size_t headDim               = args.headDim;
    std::size_t position              = args.position;
    float thetaBase                   = args.thetaBase;
    std::size_t rotaryDim             = args.rotaryDim;
    const std::size_t half            = rotaryDim / 2;
    for (std::size_t h = 0; h < numHeads; ++h) {
        const std::size_t base = h * headDim;
        for (std::size_t j = 0; j < half; ++j) {
            const double exponent = (2.0 * static_cast<double>(j)) / static_cast<double>(rotaryDim);
            const double freq     = 1.0 / std::pow(static_cast<double>(thetaBase), exponent);
            const double angle    = static_cast<double>(position) * freq;
            const double cs       = std::cos(angle);
            const double sn       = std::sin(angle);
            const double x0       = static_cast<double>(readFloat(src, base + j));
            const double x1       = static_cast<double>(readFloat(src, base + j + half));
            writeFloat(dst, base + j, static_cast<float>(x0 * cs - x1 * sn));
            writeFloat(dst, base + j + half, static_cast<float>(x0 * sn + x1 * cs));
        }
        for (std::size_t d = rotaryDim; d < headDim; ++d)
            writeFloat(dst, base + d, readFloat(src, base + d));
    }
}

/// @satisfies COMP-003-02
void ropeBatch(const ::generic::RopeBatchArgs& args) noexcept
{
    std::vector<std::byte>& dst       = args.dst;
    const std::vector<std::byte>& src = args.src;
    std::size_t numHeads              = args.numHeads;
    std::size_t headDim               = args.headDim;
    std::size_t posStart              = args.posStart;
    std::size_t batch                 = args.batch;
    float thetaBase                   = args.thetaBase;
    std::size_t rotaryDim             = args.rotaryDim;
    const std::size_t half            = rotaryDim / 2;
    const std::size_t tokenStride     = numHeads * headDim;
    for (std::size_t t = 0; t < batch; ++t) {
        const std::size_t pos = posStart + t;
        for (std::size_t h = 0; h < numHeads; ++h) {
            const std::size_t base = t * tokenStride + h * headDim;
            for (std::size_t j = 0; j < half; ++j) {
                const double exponent = (2.0 * static_cast<double>(j)) / static_cast<double>(rotaryDim);
                const double freq     = 1.0 / std::pow(static_cast<double>(thetaBase), exponent);
                const double angle    = static_cast<double>(pos) * freq;
                const double cs       = std::cos(angle);
                const double sn       = std::sin(angle);
                const double x0       = static_cast<double>(readFloat(src, base + j));
                const double x1       = static_cast<double>(readFloat(src, base + j + half));
                writeFloat(dst, base + j, static_cast<float>(x0 * cs - x1 * sn));
                writeFloat(dst, base + j + half, static_cast<float>(x0 * sn + x1 * cs));
            }
            for (std::size_t d = rotaryDim; d < headDim; ++d)
                writeFloat(dst, base + d, readFloat(src, base + d));
        }
    }
}

/// @satisfies COMP-003-07
void kvCacheAppend(const ::generic::KvAppendArgs& args) noexcept
{
    std::vector<std::byte>& kCache     = args.kCache;
    std::vector<std::byte>& vCache     = args.vCache;
    const std::vector<std::byte>& kVec = args.kVec;
    const std::vector<std::byte>& vVec = args.vVec;
    std::size_t position               = args.position;
    std::size_t kvDim                  = args.kvDim;
    const std::size_t byteOffset       = position * kvDim * sizeof(float);
    const std::size_t vecBytes         = kvDim * sizeof(float);
    std::memcpy(kCache.data() + byteOffset, kVec.data(), vecBytes);
    std::memcpy(vCache.data() + byteOffset, vVec.data(), vecBytes);
}

/// @satisfies COMP-003-07
void kvCacheAppendBatch(const ::generic::KvAppendBatchArgs& args) noexcept
{
    std::vector<std::byte>& kCache     = args.kCache;
    std::vector<std::byte>& vCache     = args.vCache;
    const std::vector<std::byte>& kVec = args.kVec;
    const std::vector<std::byte>& vVec = args.vVec;
    std::size_t posStart               = args.posStart;
    std::size_t kvDim                  = args.kvDim;
    std::size_t batch                  = args.batch;
    const std::size_t byteOffset       = posStart * kvDim * sizeof(float);
    const std::size_t copyBytes        = batch * kvDim * sizeof(float);
    std::memcpy(kCache.data() + byteOffset, kVec.data(), copyBytes);
    std::memcpy(vCache.data() + byteOffset, vVec.data(), copyBytes);
}

/// @satisfies COMP-003-07
void gqaAttention(const ::generic::GqaArgs& args)
{
    const std::size_t groupSize = args.numQHeads / args.numKVHeads;
    std::vector<float> scores(args.seqLen, 0.0F);
    for (std::size_t h = 0; h < args.numQHeads; ++h) {
        gqaAttentionHead(args, h * args.headDim, h / groupSize, args.seqLen, scores);
    }
}

/// @satisfies COMP-003-07
void gqaAttentionBatch(const ::generic::GqaBatchArgs& args)
{
    const std::size_t qDim      = args.numQHeads * args.headDim;
    const std::size_t groupSize = args.numQHeads / args.numKVHeads;
    const ::generic::GqaArgs view { args.out, args.q, args.kCache, args.vCache, args.numQHeads, args.numKVHeads,
        args.headDim, args.posStart + args.batch, args.scale };
    std::vector<float> scores(args.posStart + args.batch, 0.0F);
    for (std::size_t t = 0; t < args.batch; ++t) {
        const std::size_t seqLen = args.posStart + t + 1;
        for (std::size_t h = 0; h < args.numQHeads; ++h) {
            gqaAttentionHead(view, t * qDim + h * args.headDim, h / groupSize, seqLen, scores);
        }
    }
}

/// @satisfies COMP-003-07
std::uint32_t argmax(const std::vector<std::byte>& logits, std::size_t count) noexcept
{
    float bestVal         = readFloat(logits, 0);
    std::uint32_t bestIdx = 0;
    for (std::size_t i = 1; i < count; ++i) {
        const float v = readFloat(logits, i);
        if (v > bestVal) {
            bestVal = v;
            bestIdx = static_cast<std::uint32_t>(i);
        }
    }
    return bestIdx;
}

/// @satisfies COMP-003-07
void copyFloatSlice(
    std::vector<std::byte>& dst, const std::vector<std::byte>& src, std::size_t srcOffset, std::size_t count) noexcept
{
    std::memcpy(dst.data(), src.data() + srcOffset * sizeof(float), count * sizeof(float));
}

} // namespace generic
