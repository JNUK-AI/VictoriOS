// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-003, COMP-005.
#include "generic/qwen/qwen35/Qwen35Kernels.hpp"

#include <cmath>
#include <cstring>

namespace generic::qwen::qwen35 {

namespace {

/// @brief Reads a `float` safely via `std::memcpy`.
/// @param[in] buf Backing byte vector.
/// @param[in] index Float element index.
/// @return Decoded float value.
/// @throws None (noexcept).
/// @satisfies COMP-003-04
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
/// @satisfies COMP-003-04
inline void writeFloat(std::vector<std::byte>& buf, std::size_t index, float value) noexcept
{
    std::memcpy(buf.data() + index * sizeof(float), &value, sizeof(float));
}

} // namespace

/// @satisfies COMP-003-04
void splitInterleaved(std::vector<std::byte>& firstOut, std::vector<std::byte>& secondOut,
    const std::vector<std::byte>& src, std::size_t numGroups, std::size_t halfWidth) noexcept
{
    const std::size_t halfBytes = halfWidth * sizeof(float);
    for (std::size_t g = 0; g < numGroups; ++g) {
        const std::size_t srcBase = g * 2 * halfBytes;
        const std::size_t dstBase = g * halfBytes;
        std::memcpy(firstOut.data() + dstBase, src.data() + srcBase, halfBytes);
        std::memcpy(secondOut.data() + dstBase, src.data() + srcBase + halfBytes, halfBytes);
    }
}

/// @satisfies COMP-003-04
void headRmsNorm(const ::generic::HeadRmsNormArgs& args) noexcept
{
    std::vector<std::byte>& dst          = args.dst;
    const std::vector<std::byte>& src    = args.src;
    const std::vector<std::byte>& weight = args.weight;
    std::size_t numHeads                 = args.numHeads;
    std::size_t headDim                  = args.headDim;
    float eps                            = args.eps;
    for (std::size_t h = 0; h < numHeads; ++h) {
        const std::size_t base = h * headDim;
        double sumSq           = 0.0;
        for (std::size_t d = 0; d < headDim; ++d) {
            const double v = static_cast<double>(readFloat(src, base + d));
            sumSq += v * v;
        }
        const double invRms = 1.0 / std::sqrt(sumSq / static_cast<double>(headDim) + static_cast<double>(eps));
        for (std::size_t d = 0; d < headDim; ++d)
            writeFloat(dst, base + d,
                static_cast<float>(static_cast<double>(readFloat(src, base + d)) * invRms
                    * static_cast<double>(readFloat(weight, d))));
    }
}

/// @satisfies COMP-003-04
void sigmoidMul(std::vector<std::byte>& dst, const std::vector<std::byte>& src, const std::vector<std::byte>& gate,
    std::size_t count) noexcept
{
    for (std::size_t i = 0; i < count; ++i) {
        const float g   = readFloat(gate, i);
        const float sig = 1.0F / (1.0F + std::exp(-g));
        writeFloat(dst, i, readFloat(src, i) * sig);
    }
}

/// @satisfies COMP-003-04
void causalConv1dSilu(const ::generic::CausalConvArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    std::vector<std::byte>& convState     = args.convState;
    const std::vector<std::byte>& input   = args.input;
    const std::vector<std::byte>& weights = args.weights;
    std::size_t convDim                   = args.convDim;
    std::size_t kernelSize                = args.kernelSize;
    const std::size_t stateWidth          = kernelSize - 1;
    for (std::size_t c = 0; c < convDim; ++c) {
        const std::size_t sBase = c * stateWidth;
        const std::size_t wBase = c * kernelSize;
        const float x           = readFloat(input, c);
        double acc              = 0.0;
        for (std::size_t k = 0; k < stateWidth; ++k)
            acc += static_cast<double>(readFloat(convState, sBase + k))
                * static_cast<double>(readFloat(weights, wBase + k));
        acc += static_cast<double>(x) * static_cast<double>(readFloat(weights, wBase + stateWidth));
        for (std::size_t k = 0; k + 1 < stateWidth; ++k)
            writeFloat(convState, sBase + k, readFloat(convState, sBase + k + 1));
        writeFloat(convState, sBase + stateWidth - 1, x);
        const float val = static_cast<float>(acc);
        writeFloat(dst, c, val / (1.0F + std::exp(-val)));
    }
}

/// @satisfies COMP-003-04
void causalConv1dSiluBatch(const ::generic::CausalConvBatchArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    std::vector<std::byte>& convState     = args.convState;
    const std::vector<std::byte>& input   = args.input;
    const std::vector<std::byte>& weights = args.weights;
    std::size_t convDim                   = args.convDim;
    std::size_t kernelSize                = args.kernelSize;
    std::size_t batch                     = args.batch;
    const std::size_t stateWidth          = kernelSize - 1;
    const std::size_t inStride            = (args.inputStride > 0U) ? args.inputStride : convDim;
    for (std::size_t t = 0; t < batch; ++t) {
        for (std::size_t c = 0; c < convDim; ++c) {
            const std::size_t sBase = c * stateWidth;
            const std::size_t wBase = c * kernelSize;
            const float x           = readFloat(input, t * inStride + args.inputOffset + c);
            double acc              = 0.0;
            for (std::size_t k = 0; k < stateWidth; ++k)
                acc += static_cast<double>(readFloat(convState, sBase + k))
                    * static_cast<double>(readFloat(weights, wBase + k));
            acc += static_cast<double>(x) * static_cast<double>(readFloat(weights, wBase + stateWidth));
            for (std::size_t k = 0; k + 1 < stateWidth; ++k)
                writeFloat(convState, sBase + k, readFloat(convState, sBase + k + 1));
            writeFloat(convState, sBase + stateWidth - 1, x);
            const float val = static_cast<float>(acc);
            writeFloat(dst, t * convDim + c, val / (1.0F + std::exp(-val)));
        }
    }
}

/// @satisfies COMP-003-04
void causalConv1dSiluBatchSnap(const ::generic::CausalConvSnapArgs& args) noexcept
{
    std::vector<std::byte>& dst                    = args.dst;
    std::vector<std::byte>& convState              = args.convState;
    std::span<std::vector<std::byte>* const> snaps = args.snaps;
    const std::vector<std::byte>& input            = args.input;
    const std::vector<std::byte>& weights          = args.weights;
    std::size_t convDim                            = args.convDim;
    std::size_t kernelSize                         = args.kernelSize;
    std::size_t batch                              = args.batch;
    const std::size_t stateWidth                   = kernelSize - 1;
    const std::size_t stateBytes                   = convDim * stateWidth * sizeof(float);
    const std::size_t inStride                     = (args.inputStride > 0U) ? args.inputStride : convDim;
    for (std::size_t t = 0; t < batch; ++t) {
        for (std::size_t c = 0; c < convDim; ++c) {
            const std::size_t sBase = c * stateWidth;
            const std::size_t wBase = c * kernelSize;
            const float x           = readFloat(input, t * inStride + args.inputOffset + c);
            double acc              = 0.0;
            for (std::size_t k = 0; k < stateWidth; ++k)
                acc += static_cast<double>(readFloat(convState, sBase + k))
                    * static_cast<double>(readFloat(weights, wBase + k));
            acc += static_cast<double>(x) * static_cast<double>(readFloat(weights, wBase + stateWidth));
            for (std::size_t k = 0; k + 1 < stateWidth; ++k)
                writeFloat(convState, sBase + k, readFloat(convState, sBase + k + 1));
            writeFloat(convState, sBase + stateWidth - 1, x);
            const float val = static_cast<float>(acc);
            writeFloat(dst, t * convDim + c, val / (1.0F + std::exp(-val)));
        }
        if ((t + 1 < batch) && (t < snaps.size()) && ((snaps[t]) != nullptr))
            std::memcpy(snaps[t]->data(), convState.data(), stateBytes);
    }
}

/// @satisfies COMP-003-04
void deltaNetPrepare(const ::generic::DeltaNetPrepareArgs& args) noexcept
{
    const std::size_t qkDim = args.numKHeads * args.stateDim;
    const float qScale      = 1.0F / std::sqrt(static_cast<float>(args.stateDim));
    for (std::size_t vh = 0; vh < args.numVHeads; ++vh) {
        const std::size_t kh       = vh % args.numKHeads;
        const std::size_t qSrcBase = kh * args.stateDim;
        const std::size_t kSrcBase = qkDim + kh * args.stateDim;
        const std::size_t vSrcBase = 2 * qkDim + vh * args.stateDim;
        const std::size_t dstBase  = vh * args.stateDim;
        double qSq                 = 0.0;
        double kSq                 = 0.0;
        for (std::size_t d = 0; d < args.stateDim; ++d) {
            const double qv = static_cast<double>(readFloat(args.convQkv, qSrcBase + d));
            const double kv = static_cast<double>(readFloat(args.convQkv, kSrcBase + d));
            qSq += qv * qv;
            kSq += kv * kv;
        }
        const float qNorm = qScale / std::sqrt(static_cast<float>(qSq) + args.eps);
        const float kNorm = 1.0F / std::sqrt(static_cast<float>(kSq) + args.eps);
        for (std::size_t d = 0; d < args.stateDim; ++d) {
            writeFloat(args.qOut, dstBase + d, readFloat(args.convQkv, qSrcBase + d) * qNorm);
            writeFloat(args.kOut, dstBase + d, readFloat(args.convQkv, kSrcBase + d) * kNorm);
            writeFloat(args.vOut, dstBase + d, readFloat(args.convQkv, vSrcBase + d));
        }
        const float xA = readFloat(args.alphaRaw, args.alphaOffsetOrBatch + vh) + readFloat(args.dtBias, vh);
        const float sp = xA > 20.0F ? xA : std::log1p(std::exp(xA));
        writeFloat(args.decayOut, vh, std::exp(readFloat(args.ssmA, vh) * sp));
        const float xB = readFloat(args.betaRaw, vh);
        writeFloat(args.betaOut, vh, 1.0F / (1.0F + std::exp(-xB)));
    }
}

/// @satisfies COMP-003-04
void deltaNetPrepareBatch(const ::generic::DeltaNetPrepareArgs& args) noexcept
{
    const std::size_t qkDim   = args.numKHeads * args.stateDim;
    const std::size_t vDim    = args.numVHeads * args.stateDim;
    const std::size_t convDim = 2 * qkDim + vDim;
    const float qScale        = 1.0F / std::sqrt(static_cast<float>(args.stateDim));
    for (std::size_t t = 0; t < args.alphaOffsetOrBatch; ++t) {
        for (std::size_t vh = 0; vh < args.numVHeads; ++vh) {
            const std::size_t kh       = vh % args.numKHeads;
            const std::size_t qSrcBase = t * convDim + kh * args.stateDim;
            const std::size_t kSrcBase = t * convDim + qkDim + kh * args.stateDim;
            const std::size_t vSrcBase = t * convDim + 2 * qkDim + vh * args.stateDim;
            const std::size_t dstBase  = t * vDim + vh * args.stateDim;
            double qSq                 = 0.0;
            double kSq                 = 0.0;
            for (std::size_t d = 0; d < args.stateDim; ++d) {
                const double qv = static_cast<double>(readFloat(args.convQkv, qSrcBase + d));
                const double kv = static_cast<double>(readFloat(args.convQkv, kSrcBase + d));
                qSq += qv * qv;
                kSq += kv * kv;
            }
            const float qNorm = qScale / std::sqrt(static_cast<float>(qSq) + args.eps);
            const float kNorm = 1.0F / std::sqrt(static_cast<float>(kSq) + args.eps);
            for (std::size_t d = 0; d < args.stateDim; ++d) {
                writeFloat(args.qOut, dstBase + d, readFloat(args.convQkv, qSrcBase + d) * qNorm);
                writeFloat(args.kOut, dstBase + d, readFloat(args.convQkv, kSrcBase + d) * kNorm);
                writeFloat(args.vOut, dstBase + d, readFloat(args.convQkv, vSrcBase + d));
            }
            const std::size_t baStride = (args.betaAlphaStride > 0U) ? args.betaAlphaStride : args.numVHeads;
            const float xA
                = readFloat(args.alphaRaw, t * baStride + args.alphaOffset + vh) + readFloat(args.dtBias, vh);
            const float sp = xA > 20.0F ? xA : std::log1p(std::exp(xA));
            writeFloat(args.decayOut, t * args.numVHeads + vh, std::exp(readFloat(args.ssmA, vh) * sp));
            const float xB = readFloat(args.betaRaw, t * baStride + args.betaOffset + vh);
            writeFloat(args.betaOut, t * args.numVHeads + vh, 1.0F / (1.0F + std::exp(-xB)));
        }
    }
}

/// @satisfies COMP-003-08
void gatedDeltaNetStep(const ::generic::DeltaNetStepArgs& args) noexcept
{
    std::vector<std::byte>& out         = args.out;
    std::vector<std::byte>& stateBuf    = args.stateBuf;
    const std::vector<std::byte>& q     = args.q;
    const std::vector<std::byte>& k     = args.k;
    const std::vector<std::byte>& v     = args.v;
    const std::vector<std::byte>& decay = args.decay;
    const std::vector<std::byte>& beta  = args.beta;
    std::size_t numHeads                = args.numHeads;
    std::size_t headDim                 = args.headDim;
    for (std::size_t h = 0; h < numHeads; ++h) {
        const std::size_t vecBase = h * headDim;
        const std::size_t sBase   = h * headDim * headDim;
        const float g             = readFloat(decay, h);
        const float b             = readFloat(beta, h);
        for (std::size_t j = 0; j < headDim; ++j) {
            double pred = 0.0;
            for (std::size_t i = 0; i < headDim; ++i)
                pred += static_cast<double>(readFloat(stateBuf, sBase + i * headDim + j) * g)
                    * static_cast<double>(readFloat(k, vecBase + i));
            const float bErr = b * (readFloat(v, vecBase + j) - static_cast<float>(pred));
            double acc       = 0.0;
            for (std::size_t i = 0; i < headDim; ++i) {
                const std::size_t idx = sBase + i * headDim + j;
                const float sNew      = readFloat(stateBuf, idx) * g + bErr * readFloat(k, vecBase + i);
                writeFloat(stateBuf, idx, sNew);
                acc += static_cast<double>(sNew) * static_cast<double>(readFloat(q, vecBase + i));
            }
            writeFloat(out, vecBase + j, static_cast<float>(acc));
        }
    }
}

/// @satisfies COMP-003-08
void gatedDeltaNetBatch(const ::generic::DeltaNetBatchArgs& args) noexcept
{
    std::vector<std::byte>& out         = args.out;
    std::vector<std::byte>& stateBuf    = args.stateBuf;
    const std::vector<std::byte>& q     = args.q;
    const std::vector<std::byte>& k     = args.k;
    const std::vector<std::byte>& v     = args.v;
    const std::vector<std::byte>& decay = args.decay;
    const std::vector<std::byte>& beta  = args.beta;
    std::size_t numHeads                = args.numHeads;
    std::size_t headDim                 = args.headDim;
    std::size_t batch                   = args.batch;
    const std::size_t vecTotal          = numHeads * headDim;
    for (std::size_t t = 0; t < batch; ++t) {
        for (std::size_t h = 0; h < numHeads; ++h) {
            const std::size_t vecBase = t * vecTotal + h * headDim;
            const std::size_t sBase   = h * headDim * headDim;
            const float g             = readFloat(decay, t * numHeads + h);
            const float b             = readFloat(beta, t * numHeads + h);
            for (std::size_t j = 0; j < headDim; ++j) {
                double pred = 0.0;
                for (std::size_t i = 0; i < headDim; ++i)
                    pred += static_cast<double>(readFloat(stateBuf, sBase + i * headDim + j) * g)
                        * static_cast<double>(readFloat(k, vecBase + i));
                const float bErr = b * (readFloat(v, vecBase + j) - static_cast<float>(pred));
                double acc       = 0.0;
                for (std::size_t i = 0; i < headDim; ++i) {
                    const std::size_t idx = sBase + i * headDim + j;
                    const float sNew      = readFloat(stateBuf, idx) * g + bErr * readFloat(k, vecBase + i);
                    writeFloat(stateBuf, idx, sNew);
                    acc += static_cast<double>(sNew) * static_cast<double>(readFloat(q, vecBase + i));
                }
                writeFloat(out, vecBase + j, static_cast<float>(acc));
            }
        }
    }
}

/// @satisfies COMP-003-08
void gatedDeltaNetBatchSnap(const ::generic::DeltaNetSnapArgs& args) noexcept
{
    std::vector<std::byte>& out                    = args.out;
    std::vector<std::byte>& stateBuf               = args.stateBuf;
    std::span<std::vector<std::byte>* const> snaps = args.snaps;
    const std::vector<std::byte>& q                = args.q;
    const std::vector<std::byte>& k                = args.k;
    const std::vector<std::byte>& v                = args.v;
    const std::vector<std::byte>& decay            = args.decay;
    const std::vector<std::byte>& beta             = args.beta;
    std::size_t numHeads                           = args.numHeads;
    std::size_t headDim                            = args.headDim;
    std::size_t batch                              = args.batch;
    const std::size_t vecTotal                     = numHeads * headDim;
    const std::size_t stateBytes                   = numHeads * headDim * headDim * sizeof(float);
    for (std::size_t t = 0; t < batch; ++t) {
        for (std::size_t h = 0; h < numHeads; ++h) {
            const std::size_t vecBase = t * vecTotal + h * headDim;
            const std::size_t sBase   = h * headDim * headDim;
            const float g             = readFloat(decay, t * numHeads + h);
            const float b             = readFloat(beta, t * numHeads + h);
            for (std::size_t j = 0; j < headDim; ++j) {
                double pred = 0.0;
                for (std::size_t i = 0; i < headDim; ++i)
                    pred += static_cast<double>(readFloat(stateBuf, sBase + i * headDim + j) * g)
                        * static_cast<double>(readFloat(k, vecBase + i));
                const float bErr = b * (readFloat(v, vecBase + j) - static_cast<float>(pred));
                double acc       = 0.0;
                for (std::size_t i = 0; i < headDim; ++i) {
                    const std::size_t idx = sBase + i * headDim + j;
                    const float sNew      = readFloat(stateBuf, idx) * g + bErr * readFloat(k, vecBase + i);
                    writeFloat(stateBuf, idx, sNew);
                    acc += static_cast<double>(sNew) * static_cast<double>(readFloat(q, vecBase + i));
                }
                writeFloat(out, vecBase + j, static_cast<float>(acc));
            }
        }
        if ((t + 1 < batch) && (t < snaps.size()) && ((snaps[t]) != nullptr))
            std::memcpy(snaps[t]->data(), stateBuf.data(), stateBytes);
    }
}

/// @satisfies COMP-003-08
void gatedRmsNormSilu(const ::generic::GatedRmsNormArgs& args) noexcept
{
    std::vector<std::byte>& dst          = args.dst;
    const std::vector<std::byte>& src    = args.src;
    const std::vector<std::byte>& weight = args.weight;
    const std::vector<std::byte>& gate   = args.gate;
    std::size_t numHeads                 = args.numHeads;
    std::size_t headDim                  = args.headDim;
    float eps                            = args.eps;
    for (std::size_t h = 0; h < numHeads; ++h) {
        const std::size_t base = h * headDim;
        double sumSq           = 0.0;
        for (std::size_t d = 0; d < headDim; ++d) {
            const double v = static_cast<double>(readFloat(src, base + d));
            sumSq += v * v;
        }
        const double invRms = 1.0 / std::sqrt(sumSq / static_cast<double>(headDim) + static_cast<double>(eps));
        for (std::size_t d = 0; d < headDim; ++d) {
            const float g    = readFloat(gate, base + d);
            const float silu = g / (1.0F + std::exp(-g));
            const float norm = static_cast<float>(
                static_cast<double>(readFloat(src, base + d)) * invRms * static_cast<double>(readFloat(weight, d)));
            writeFloat(dst, base + d, norm * silu);
        }
    }
}

/// @satisfies COMP-003-08
void addRmsNorm(const ::generic::AddRmsNormArgs& args) noexcept
{
    std::vector<std::byte>& residual     = args.residual;
    std::vector<std::byte>& normOut      = args.normOut;
    const std::vector<std::byte>& delta  = args.delta;
    const std::vector<std::byte>& weight = args.weight;
    std::size_t count                    = args.count;
    float eps                            = args.eps;
    double sumSq                         = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const float r = readFloat(residual, i) + readFloat(delta, i);
        writeFloat(residual, i, r);
        sumSq += static_cast<double>(r) * static_cast<double>(r);
    }
    const double invRms = 1.0 / std::sqrt(sumSq / static_cast<double>(count) + static_cast<double>(eps));
    for (std::size_t i = 0; i < count; ++i)
        writeFloat(normOut, i,
            static_cast<float>(
                static_cast<double>(readFloat(residual, i)) * invRms * static_cast<double>(readFloat(weight, i))));
}

/// @satisfies COMP-003-08
void addRmsNormBatch(const ::generic::AddRmsNormBatchArgs& args) noexcept
{
    std::vector<std::byte>& residual     = args.residual;
    std::vector<std::byte>& normOut      = args.normOut;
    const std::vector<std::byte>& delta  = args.delta;
    const std::vector<std::byte>& weight = args.weight;
    std::size_t count                    = args.count;
    float eps                            = args.eps;
    std::size_t batch                    = args.batch;
    for (std::size_t t = 0; t < batch; ++t) {
        const std::size_t base = t * count;
        double sumSq           = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            const float r = readFloat(residual, base + i) + readFloat(delta, base + i);
            writeFloat(residual, base + i, r);
            sumSq += static_cast<double>(r) * static_cast<double>(r);
        }
        const double invRms = 1.0 / std::sqrt(sumSq / static_cast<double>(count) + static_cast<double>(eps));
        for (std::size_t i = 0; i < count; ++i)
            writeFloat(normOut, base + i,
                static_cast<float>(static_cast<double>(readFloat(residual, base + i)) * invRms
                    * static_cast<double>(readFloat(weight, i))));
    }
}

} // namespace generic::qwen::qwen35
