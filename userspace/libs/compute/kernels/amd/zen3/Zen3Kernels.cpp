// REQ-007, REQ-008, REQ-009, REQ-010, REQ-011 / COMP-002, COMP-003, COMP-005.
#include "amd/zen3/Zen3Kernels.hpp"

#include "generic/CoreKernels.hpp"
#include "gguf/Quant.hpp"
#include "gguf/Types.hpp"
#include "x86_64/generic/X8664Kernels.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(__x86_64__) || defined(_M_X64)
#include <cpuid.h>
#endif

#if defined(__AVX2__) && defined(__FMA__) && defined(__F16C__)
#include <immintrin.h>
#define HERALD_HAVE_AMD_ZEN3_AVX2 1
#else
#define HERALD_HAVE_AMD_ZEN3_AVX2 0
#endif

namespace amd::zen3 {

/// @satisfies COMP-005-08
CpuFeatures queryHostCpuFeatures()
{
    CpuFeatures f;
#if defined(__x86_64__) || defined(_M_X64)
    unsigned int eax = 0;
    unsigned int ebx = 0;
    unsigned int ecx = 0;
    unsigned int edx = 0;
    if ((__get_cpuid(0, &eax, &ebx, &ecx, &edx) != 0)) {
        const unsigned int maxLeaf = eax;
        char vendor[13] {};
        std::memcpy(vendor + 0, &ebx, 4);
        std::memcpy(vendor + 4, &edx, 4);
        std::memcpy(vendor + 8, &ecx, 4);
        vendor[12] = '\0';
        f.vendor   = vendor;

        if ((maxLeaf >= 1) && (__get_cpuid(1, &eax, &ebx, &ecx, &edx) != 0)) {
            const std::uint32_t baseFamily = (eax >> 8U) & 0xFU;
            const std::uint32_t extFamily  = (eax >> 20U) & 0xFFU;
            f.family                       = (baseFamily == 0xFU) ? (baseFamily + extFamily) : baseFamily;
            f.hasSse2                      = (edx & (1U << 26U)) != 0;
            f.hasFma                       = (ecx & (1U << 12U)) != 0;
            f.hasF16c                      = (ecx & (1U << 29U)) != 0;
            const bool hasOsxsave          = (ecx & (1U << 27U)) != 0;
            if (hasOsxsave) {
                std::uint32_t xcrLo = 0;
                std::uint32_t xcrHi = 0;
                __asm__ volatile("xgetbv" : "=a"(xcrLo), "=d"(xcrHi) : "c"(0));
                f.osSupportsAvx = (xcrLo & 0x6U) == 0x6U;
            }
        }
        if ((maxLeaf >= 7) && (__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx) != 0))
            f.hasAvx2 = (ebx & (1U << 5U)) != 0;
    }
#endif
    return f;
}

/// @satisfies COMP-005-08
std::string_view detectCpuProfile(const CpuFeatures& features) noexcept
{
    if ((features.vendor == "AuthenticAMD") && (features.family >= 0x19U) && features.hasAvx2 && features.hasFma
        && features.hasF16c && features.osSupportsAvx) {
        return "amd/zen3";
    }
    if (features.hasSse2)
        return "x86_64/generic";
    return "generic";
}

/// @satisfies COMP-005-08
bool isAvailable() noexcept
{
#if HERALD_HAVE_AMD_ZEN3_AVX2
    static const bool supported = (detectCpuProfile(queryHostCpuFeatures()) == "amd/zen3");
    return supported;
#else
    return false;
#endif
}

#if HERALD_HAVE_AMD_ZEN3_AVX2

namespace {

/// @brief Horizontal sum of 8 packed floats in an AVX2 register.
/// @param[in] v 256-bit float vector.
/// @return Sum of all 8 lanes.
/// @throws None (noexcept).
[[nodiscard]] inline float hsum256Ps(__m256 v) noexcept
{
    __m128 lo   = _mm256_castps256_ps128(v);
    __m128 hi   = _mm256_extractf128_ps(v, 1);
    __m128 sum  = _mm_add_ps(lo, hi);
    __m128 shuf = _mm_shuffle_ps(sum, sum, _MM_SHUFFLE(2, 3, 0, 1));
    sum         = _mm_add_ps(sum, shuf);
    shuf        = _mm_movehl_ps(shuf, sum);
    sum         = _mm_add_ss(sum, shuf);
    return _mm_cvtss_f32(sum);
}

/// @brief Hardware F16C conversion of IEEE binary16 bits to binary32 float.
/// @param[in] bits Raw 16-bit IEEE binary16 value.
/// @return Converted `float`.
/// @throws None (noexcept).
[[nodiscard]] inline float f16ToF32(std::uint16_t bits) noexcept
{
    return _cvtsh_ss(bits);
}

/// @brief Unpacks a 6-bit `(scale, min)` pair from a `Q4_K`/`Q5_K` 12-byte scale table.
/// @param[in] index Sub-block index in `[0, 7]`.
/// @param[in] scales Packed 12-byte scale/min array.
/// @param[out] sc Unpacked 6-bit scale.
/// @param[out] m Unpacked 6-bit minimum.
/// @throws None (noexcept).
inline void unpackScaleMinK4(int index, const std::uint8_t scales[12], std::uint8_t& sc, std::uint8_t& m) noexcept
{
    if (index < 4) {
        sc = static_cast<std::uint8_t>(scales[index] & 63U);
        m  = static_cast<std::uint8_t>(scales[index + 4] & 63U);
    } else {
        sc = static_cast<std::uint8_t>((scales[index + 4] & 0x0FU) | ((scales[index - 4] >> 6) << 4));
        m  = static_cast<std::uint8_t>((scales[index + 4] >> 4) | ((scales[index] >> 6) << 4));
    }
}

/// @brief Converts 8 unsigned bytes from the low 64 bits of `x` to 8 AVX2 `float` lanes.
/// @param[in] x 128-bit register holding unsigned bytes in its low 64 bits.
/// @return 256-bit vector of 8 floats.
/// @throws None (noexcept).
[[nodiscard]] inline __m256 u8Low8ToF32(__m128i x) noexcept
{
    return _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(x));
}

/// @brief Converts 8 signed bytes from the low 64 bits of `x` to 8 AVX2 `float` lanes.
/// @param[in] x 128-bit register holding signed bytes in its low 64 bits.
/// @return 256-bit vector of 8 floats.
/// @throws None (noexcept).
[[nodiscard]] inline __m256 i8Low8ToF32(__m128i x) noexcept
{
    return _mm256_cvtepi32_ps(_mm256_cvtepi8_epi32(x));
}

/// @brief AVX2+FMA3 dot product of two contiguous float arrays.
/// @param[in] a First float pointer.
/// @param[in] b Second float pointer.
/// @param[in] count Element count.
/// @return Inner product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotF32Avx2(const float* a, const float* b, std::size_t count) noexcept
{
    __m256 acc0   = _mm256_setzero_ps();
    __m256 acc1   = _mm256_setzero_ps();
    std::size_t i = 0;
    for (; i + 16 <= count; i += 16) {
        acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), acc0);
        acc1 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i + 8), _mm256_loadu_ps(b + i + 8), acc1);
    }
    for (; i + 8 <= count; i += 8)
        acc0 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), acc0);
    float sum = hsum256Ps(_mm256_add_ps(acc0, acc1));
    for (; i < count; ++i)
        sum += a[i] * b[i];
    return sum;
}

/// @brief Computes the weighted and unweighted AVX2 dot products for one 32-element K-quant sub-block.
/// @param[in] qAll Packed 256-bit vector holding 32 unsigned byte weights.
/// @param[in] v Pointer to 32 contiguous FP32 activations.
/// @param[out] outSumV Sum of the 32 activation elements.
/// @return Weighted dot product `sum(q[i] * v[i])`.
/// @throws None (noexcept).
[[nodiscard, gnu::always_inline]] inline float dotU8x32Avx2(__m256i qAll, const float* v, float& outSumV) noexcept
{
    const __m128i q0 = _mm256_castsi256_si128(qAll);
    const __m128i q1 = _mm256_extracti128_si256(qAll, 1);
    const __m256 x0  = _mm256_loadu_ps(v + 0);
    const __m256 x1  = _mm256_loadu_ps(v + 8);
    const __m256 x2  = _mm256_loadu_ps(v + 16);
    const __m256 x3  = _mm256_loadu_ps(v + 24);
    __m256 qv        = _mm256_mul_ps(u8Low8ToF32(q0), x0);
    qv               = _mm256_fmadd_ps(u8Low8ToF32(_mm_srli_si128(q0, 8)), x1, qv);
    qv               = _mm256_fmadd_ps(u8Low8ToF32(q1), x2, qv);
    qv               = _mm256_fmadd_ps(u8Low8ToF32(_mm_srli_si128(q1, 8)), x3, qv);
    outSumV          = hsum256Ps(_mm256_add_ps(_mm256_add_ps(x0, x1), _mm256_add_ps(x2, x3)));
    return hsum256Ps(qv);
}

/// @brief Computes one 16-element centred `Q6_K` AVX2 dot product.
/// @param[in] q16 128-bit vector holding 16 unsigned 6-bit weights.
/// @param[in] v Pointer to 16 contiguous FP32 activations.
/// @return Centred dot product `sum((q[i] - 32) * v[i])`.
/// @throws None (noexcept).
[[nodiscard, gnu::always_inline]] inline float dotQ6K16Avx2(__m128i q16, const float* v) noexcept
{
    const __m256 thirtyTwo = _mm256_set1_ps(32.0F);
    __m256 acc             = _mm256_mul_ps(_mm256_sub_ps(u8Low8ToF32(q16), thirtyTwo), _mm256_loadu_ps(v + 0));

    acc = _mm256_fmadd_ps(_mm256_sub_ps(u8Low8ToF32(_mm_srli_si128(q16, 8)), thirtyTwo), _mm256_loadu_ps(v + 8), acc);
    return hsum256Ps(acc);
}

/// @brief Fused AVX2+FMA3+F16C `Q4_K` super-block dot product.
/// @param[in] blk `Q4_K` super-block (144 bytes).
/// @param[in] v Activation slice of 256 floats.
/// @return Block dot product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ4KAvx2(const gguf::BlockQ4K& blk, const float* v) noexcept
{
    const float d          = f16ToF32(blk.d);
    const float dmin       = f16ToF32(blk.dmin);
    const __m256i mask0F   = _mm256_set1_epi8(0x0F);
    float acc              = 0.0F;
    int subBlock           = 0;
    const std::uint8_t* qs = blk.qs;
    for (int j = 0; j < 256; j += 64) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);
        const __m256i raw = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(qs)));
        float svLo        = 0.0F;
        float svHi        = 0.0F;
        const float qvLo  = dotU8x32Avx2(_mm256_and_si256(raw, mask0F), v + j, svLo);
        const float qvHi  = dotU8x32Avx2(_mm256_and_si256(_mm256_srli_epi16(raw, 4), mask0F), v + j + 32, svHi);
        acc += (d * static_cast<float>(sc0)) * qvLo - (dmin * static_cast<float>(m0)) * svLo;
        acc += (d * static_cast<float>(sc1)) * qvHi - (dmin * static_cast<float>(m1)) * svHi;
        qs += 32;
        subBlock += 2;
    }
    return acc;
}

/// @brief Fused AVX2+FMA3+F16C `Q5_K` super-block dot product.
/// @param[in] blk `Q5_K` super-block (176 bytes).
/// @param[in] v Activation slice of 256 floats.
/// @return Block dot product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ5KAvx2(const gguf::BlockQ5K& blk, const float* v) noexcept
{
    const float d          = f16ToF32(blk.d);
    const float dmin       = f16ToF32(blk.dmin);
    const __m256i mask0F   = _mm256_set1_epi8(0x0F);
    const __m256i mask1    = _mm256_set1_epi8(1);
    const __m256i rawH     = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(blk.qh)));
    float acc              = 0.0F;
    int subBlock           = 0;
    const std::uint8_t* ql = blk.qs;
    for (int j = 0; j < 256; j += 64) {
        std::uint8_t sc0 = 0;
        std::uint8_t m0  = 0;
        std::uint8_t sc1 = 0;
        std::uint8_t m1  = 0;
        unpackScaleMinK4(subBlock + 0, blk.scales, sc0, m0);
        unpackScaleMinK4(subBlock + 1, blk.scales, sc1, m1);
        const __m256i rawL = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(ql)));
        const __m256i hbLo = _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, subBlock), mask1), 4);
        const __m256i hbHi = _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, subBlock + 1), mask1), 4);
        float svLo         = 0.0F;
        float svHi         = 0.0F;
        const float qvLo   = dotU8x32Avx2(_mm256_or_si256(_mm256_and_si256(rawL, mask0F), hbLo), v + j, svLo);
        const float qvHi   = dotU8x32Avx2(
            _mm256_or_si256(_mm256_and_si256(_mm256_srli_epi16(rawL, 4), mask0F), hbHi), v + j + 32, svHi);
        acc += (d * static_cast<float>(sc0)) * qvLo - (dmin * static_cast<float>(m0)) * svLo;
        acc += (d * static_cast<float>(sc1)) * qvHi - (dmin * static_cast<float>(m1)) * svHi;
        ql += 32;
        subBlock += 2;
    }
    return acc;
}

/// @brief Fused AVX2+FMA3+F16C `Q6_K` super-block dot product.
/// @param[in] blk `Q6_K` super-block (210 bytes).
/// @param[in] v Activation slice of 256 floats.
/// @return Block dot product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ6KAvx2(const gguf::BlockQ6K& blk, const float* v) noexcept
{
    const float d          = f16ToF32(blk.d);
    const __m256i mask0F   = _mm256_set1_epi8(0x0F);
    const __m256i mask03   = _mm256_set1_epi8(0x03);
    const std::uint8_t* ql = blk.ql;
    const std::uint8_t* qh = blk.qh;
    const std::int8_t* sc  = blk.scales;
    float acc              = 0.0F;
    for (std::size_t n = 0; n < 256; n += 128) {
        const __m256i rawL0 = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(ql)));
        const __m256i rawL1 = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(ql + 32)));
        const __m256i rawH  = _mm256_loadu_si256(static_cast<const __m256i*>(static_cast<const void*>(qh)));
        const __m256i q1All
            = _mm256_or_si256(_mm256_and_si256(rawL0, mask0F), _mm256_slli_epi16(_mm256_and_si256(rawH, mask03), 4));
        const __m256i q2All = _mm256_or_si256(_mm256_and_si256(rawL1, mask0F),
            _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, 2), mask03), 4));
        const __m256i q3All = _mm256_or_si256(_mm256_and_si256(_mm256_srli_epi16(rawL0, 4), mask0F),
            _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, 4), mask03), 4));
        const __m256i q4All = _mm256_or_si256(_mm256_and_si256(_mm256_srli_epi16(rawL1, 4), mask0F),
            _mm256_slli_epi16(_mm256_and_si256(_mm256_srli_epi16(rawH, 6), mask03), 4));
        for (std::size_t half = 0; half < 2; ++half) {
            const std::size_t off = n + half * 16;
            const __m128i q1h     = (half == 0) ? _mm256_castsi256_si128(q1All) : _mm256_extracti128_si256(q1All, 1);
            const __m128i q2h     = (half == 0) ? _mm256_castsi256_si128(q2All) : _mm256_extracti128_si256(q2All, 1);
            const __m128i q3h     = (half == 0) ? _mm256_castsi256_si128(q3All) : _mm256_extracti128_si256(q3All, 1);
            const __m128i q4h     = (half == 0) ? _mm256_castsi256_si128(q4All) : _mm256_extracti128_si256(q4All, 1);
            acc += (d * static_cast<float>(sc[half + 0])) * dotQ6K16Avx2(q1h, v + off + 0);
            acc += (d * static_cast<float>(sc[half + 2])) * dotQ6K16Avx2(q2h, v + off + 32);
            acc += (d * static_cast<float>(sc[half + 4])) * dotQ6K16Avx2(q3h, v + off + 64);
            acc += (d * static_cast<float>(sc[half + 6])) * dotQ6K16Avx2(q4h, v + off + 96);
        }
        ql += 64;
        qh += 32;
        sc += 8;
    }
    return acc;
}

/// @brief Fused AVX2+FMA3+F16C `Q8_0` 32-element block dot product.
/// @param[in] blk `Q8_0` block (34 bytes).
/// @param[in] v Activation slice of 32 floats.
/// @return Block dot product.
/// @throws None (noexcept).
[[nodiscard]] inline float dotBlockQ80Avx2(const gguf::BlockQ80& blk, const float* v) noexcept
{
    const float d    = f16ToF32(blk.d);
    const __m128i lo = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qs)));
    const __m128i hi = _mm_loadu_si128(static_cast<const __m128i*>(static_cast<const void*>(blk.qs + 16)));
    __m256 acc0      = _mm256_mul_ps(i8Low8ToF32(lo), _mm256_loadu_ps(v + 0));
    __m256 acc1      = _mm256_mul_ps(i8Low8ToF32(_mm_srli_si128(lo, 8)), _mm256_loadu_ps(v + 8));
    acc0             = _mm256_fmadd_ps(i8Low8ToF32(hi), _mm256_loadu_ps(v + 16), acc0);
    acc1             = _mm256_fmadd_ps(i8Low8ToF32(_mm_srli_si128(hi, 8)), _mm256_loadu_ps(v + 24), acc1);
    return d * hsum256Ps(_mm256_add_ps(acc0, acc1));
}

/// @brief Minimum row count threshold for waking worker threads on matrix ops.
inline constexpr std::size_t minParallelRows = 16;

/// @brief Context passed to row-parallel F32 matrix-vector worker slices.
struct MatVecF32Ctx {
    float* dst; ///< Output float pointer.
    const float* weights; ///< Row-major F32 weight pointer.
    const float* vec; ///< Input activation pointer.
    std::size_t cols; ///< Inner dimension.
};

/// @brief Context passed to row-parallel quantized matrix-vector worker slices.
struct MatVecQuantCtx {
    float* dst; ///< Output float pointer.
    const std::byte* weights; ///< Row-major quantized weight pointer.
    const float* vec; ///< Input activation pointer.
    std::size_t cols; ///< Inner dimension.
    std::size_t blocksPerRow; ///< Quantized blocks per row.
};

/// @brief Context passed to row-parallel fused Q4_K SwiGLU.
struct FusedSwiGluCtx {
    float* dst; ///< Output pointer.
    const std::byte* gateWeights; ///< Gate Q4_K weights.
    const std::byte* upWeights; ///< Up Q4_K weights.
    const float* vec; ///< Input vector.
    std::size_t cols; ///< Inner dimension.
    std::size_t blocksPerRow; ///< Super-blocks per row.
};

/// @brief Context passed to row-parallel batched matrix multiplication.
struct MatMatCtx {
    float* dst; ///< Output buffer (`batch * rows`).
    const std::byte* weights; ///< Weight pointer.
    const float* x; ///< Input batch pointer (`batch * cols`).
    std::size_t rows; ///< Output row count.
    std::size_t cols; ///< Inner dimension.
    std::size_t batch; ///< Batch size.
    std::size_t blocksPerRow; ///< Blocks per row (unused for F32).
};

} // namespace

void matVecF32(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecF32Ctx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights            = static_cast<const float*>(static_cast<const void*>(weights.data())),
        .vec                = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols               = cols };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecF32Ctx* c = static_cast<const MatVecF32Ctx*>(raw);
            for (std::size_t r = begin; r < end; ++r)
                c->dst[r] = dotF32Avx2(c->weights + r * c->cols, c->vec, c->cols);
        },
        &ctx);
}

void matVecQ4K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q4KBlockBytes;
            for (std::size_t r = begin; r < end; ++r) {
                const std::byte* rowPtr = c->weights + r * rowBytes;
                float acc               = 0.0F;
                for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                    gguf::BlockQ4K blk {};
                    std::memcpy(&blk, rowPtr + b * gguf::q4KBlockBytes, sizeof(blk));
                    acc += dotBlockQ4KAvx2(blk, c->vec + b * gguf::superBlockElements);
                }
                c->dst[r] = acc;
            }
        },
        &ctx);
}

void matVecQ5K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q5KBlockBytes;
            for (std::size_t r = begin; r < end; ++r) {
                const std::byte* rowPtr = c->weights + r * rowBytes;
                float acc               = 0.0F;
                for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                    gguf::BlockQ5K blk {};
                    std::memcpy(&blk, rowPtr + b * gguf::q5KBlockBytes, sizeof(blk));
                    acc += dotBlockQ5KAvx2(blk, c->vec + b * gguf::superBlockElements);
                }
                c->dst[r] = acc;
            }
        },
        &ctx);
}

void matVecQ6K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q6KBlockBytes;
            for (std::size_t r = begin; r < end; ++r) {
                const std::byte* rowPtr = c->weights + r * rowBytes;
                float acc               = 0.0F;
                for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                    gguf::BlockQ6K blk {};
                    std::memcpy(&blk, rowPtr + b * gguf::q6KBlockBytes, sizeof(blk));
                    acc += dotBlockQ6KAvx2(blk, c->vec + b * gguf::superBlockElements);
                }
                c->dst[r] = acc;
            }
        },
        &ctx);
}

void matVecQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;

    MatVecQuantCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights              = weights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::q80BlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatVecQuantCtx* c    = static_cast<const MatVecQuantCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q80BlockBytes;
            for (std::size_t r = begin; r < end; ++r) {
                const std::byte* rowPtr = c->weights + r * rowBytes;
                float acc               = 0.0F;
                for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                    gguf::BlockQ80 blk {};
                    std::memcpy(&blk, rowPtr + b * gguf::q80BlockBytes, sizeof(blk));
                    acc += dotBlockQ80Avx2(blk, c->vec + b * gguf::q80BlockElements);
                }
                c->dst[r] = acc;
            }
        },
        &ctx);
}

void matMatF32(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;

    MatMatCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .weights         = weights.data(),
        .x               = static_cast<const float*>(static_cast<const void*>(x.data())),
        .rows            = rows,
        .cols            = cols,
        .batch           = batch,
        .blocksPerRow    = 0 };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const MatMatCtx* c = static_cast<const MatMatCtx*>(raw);
            const auto* w      = static_cast<const float*>(static_cast<const void*>(c->weights));
            for (std::size_t r = begin; r < end; ++r) {
                const float* row = w + r * c->cols;
                for (std::size_t t = 0; t < c->batch; ++t)
                    c->dst[t * c->rows + r] = dotF32Avx2(row, c->x + t * c->cols, c->cols);
            }
        },
        &ctx);
}

void fusedSwiGluQ4K(x86_64::generic::ThreadPool& pool, const ::generic::FusedSwiGluArgs& args) noexcept
{
    std::vector<std::byte>& dst               = args.dst;
    const std::vector<std::byte>& gateWeights = args.gateWeights;
    const std::vector<std::byte>& upWeights   = args.upWeights;
    const std::vector<std::byte>& vec         = args.vec;
    std::size_t rows                          = args.rows;
    std::size_t cols                          = args.cols;

    FusedSwiGluCtx ctx { .dst = static_cast<float*>(static_cast<void*>(dst.data())),
        .gateWeights          = gateWeights.data(),
        .upWeights            = upWeights.data(),
        .vec                  = static_cast<const float*>(static_cast<const void*>(vec.data())),
        .cols                 = cols,
        .blocksPerRow         = cols / gguf::superBlockElements };
    pool.parallelFor(
        rows, minParallelRows,
        [](std::size_t begin, std::size_t end, const void* raw) noexcept {
            const FusedSwiGluCtx* c    = static_cast<const FusedSwiGluCtx*>(raw);
            const std::size_t rowBytes = c->blocksPerRow * gguf::q4KBlockBytes;
            for (std::size_t r = begin; r < end; ++r) {
                const std::byte* gp = c->gateWeights + r * rowBytes;
                const std::byte* up = c->upWeights + r * rowBytes;
                float g             = 0.0F;
                float u             = 0.0F;
                for (std::size_t b = 0; b < c->blocksPerRow; ++b) {
                    gguf::BlockQ4K bg {};
                    gguf::BlockQ4K bu {};
                    std::memcpy(&bg, gp + b * gguf::q4KBlockBytes, sizeof(bg));
                    std::memcpy(&bu, up + b * gguf::q4KBlockBytes, sizeof(bu));
                    const float* vp = c->vec + b * gguf::superBlockElements;
                    g += dotBlockQ4KAvx2(bg, vp);
                    u += dotBlockQ4KAvx2(bu, vp);
                }
                c->dst[r] = (g / (1.0F + std::exp(-g))) * u;
            }
        },
        &ctx);
}

float dotRowF32(const std::byte* src, const float* vec, std::size_t cols) noexcept
{
    return dotF32Avx2(static_cast<const float*>(static_cast<const void*>(src)), vec, cols);
}

float dotRowQ4K(const std::byte* src, const float* vec, std::size_t cols) noexcept
{
    const std::size_t blocks = cols / gguf::superBlockElements;
    float acc                = 0.0F;
    for (std::size_t b = 0; b < blocks; ++b) {
        gguf::BlockQ4K blk {};
        std::memcpy(&blk, src + b * gguf::q4KBlockBytes, sizeof(blk));
        acc += dotBlockQ4KAvx2(blk, vec + b * gguf::superBlockElements);
    }
    return acc;
}

float dotRowQ5K(const std::byte* src, const float* vec, std::size_t cols) noexcept
{
    const std::size_t blocks = cols / gguf::superBlockElements;
    float acc                = 0.0F;
    for (std::size_t b = 0; b < blocks; ++b) {
        gguf::BlockQ5K blk {};
        std::memcpy(&blk, src + b * gguf::q5KBlockBytes, sizeof(blk));
        acc += dotBlockQ5KAvx2(blk, vec + b * gguf::superBlockElements);
    }
    return acc;
}

float dotRowQ6K(const std::byte* src, const float* vec, std::size_t cols) noexcept
{
    const std::size_t blocks = cols / gguf::superBlockElements;
    float acc                = 0.0F;
    for (std::size_t b = 0; b < blocks; ++b) {
        gguf::BlockQ6K blk {};
        std::memcpy(&blk, src + b * gguf::q6KBlockBytes, sizeof(blk));
        acc += dotBlockQ6KAvx2(blk, vec + b * gguf::superBlockElements);
    }
    return acc;
}

float dotRowQ80(const std::byte* src, const float* vec, std::size_t cols) noexcept
{
    const std::size_t blocks = cols / gguf::q80BlockElements;
    float acc                = 0.0F;
    for (std::size_t b = 0; b < blocks; ++b) {
        gguf::BlockQ80 blk {};
        std::memcpy(&blk, src + b * gguf::q80BlockBytes, sizeof(blk));
        acc += dotBlockQ80Avx2(blk, vec + b * gguf::q80BlockElements);
    }
    return acc;
}

void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept
{
    const auto* xp      = static_cast<const float*>(static_cast<const void*>(x.data()));
    const auto* wp      = static_cast<const float*>(static_cast<const void*>(weight.data()));
    auto* dp            = static_cast<float*>(static_cast<void*>(dst.data()));
    const float sumSq   = dotF32Avx2(xp, xp, count);
    const float invRms  = 1.0F / std::sqrt(sumSq / static_cast<float>(count) + eps);
    const __m256 scaleV = _mm256_set1_ps(invRms);
    std::size_t i       = 0;
    for (; i + 8 <= count; i += 8)
        _mm256_storeu_ps(
            dp + i, _mm256_mul_ps(_mm256_mul_ps(_mm256_loadu_ps(xp + i), scaleV), _mm256_loadu_ps(wp + i)));
    for (; i < count; ++i)
        dp[i] = xp[i] * invRms * wp[i];
}
std::uint32_t argmax(
    x86_64::generic::ThreadPool& pool, const std::vector<std::byte>& logits, std::size_t count) noexcept
{
    return x86_64::generic::argmax(pool, logits, count);
}
#else

/// @satisfies COMP-005-08
void matVecF32(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    x86_64::generic::matVecF32(pool, args);
}
/// @satisfies COMP-005-08
void matVecQ4K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    x86_64::generic::matVecQ4K(pool, args);
}
/// @satisfies COMP-005-08
void matVecQ5K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    x86_64::generic::matVecQ5K(pool, args);
}
/// @satisfies COMP-005-08
void matVecQ6K(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    x86_64::generic::matVecQ6K(pool, args);
}
/// @satisfies COMP-005-08
void matVecQ80(x86_64::generic::ThreadPool& pool, const ::generic::MatVecArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& vec     = args.vec;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    x86_64::generic::matVecQ80(pool, args);
}
/// @satisfies COMP-005-08
void matMatF32(x86_64::generic::ThreadPool& pool, const ::generic::MatMatArgs& args) noexcept
{
    std::vector<std::byte>& dst           = args.dst;
    const std::vector<std::byte>& weights = args.weights;
    const std::vector<std::byte>& x       = args.x;
    std::size_t rows                      = args.rows;
    std::size_t cols                      = args.cols;
    std::size_t batch                     = args.batch;
    x86_64::generic::matMatF32(pool, args);
}
/// @satisfies COMP-005-08
void fusedSwiGluQ4K(x86_64::generic::ThreadPool& pool, const ::generic::FusedSwiGluArgs& args) noexcept
{
    std::vector<std::byte>& dst               = args.dst;
    const std::vector<std::byte>& gateWeights = args.gateWeights;
    const std::vector<std::byte>& upWeights   = args.upWeights;
    const std::vector<std::byte>& vec         = args.vec;
    std::size_t rows                          = args.rows;
    std::size_t cols                          = args.cols;
    x86_64::generic::fusedSwiGluQ4K(pool, args);
}
/// @satisfies COMP-005-13
float dotRowF32([[maybe_unused]] const std::byte* src, [[maybe_unused]] const float* vec,
    [[maybe_unused]] std::size_t cols) noexcept
{
    return 0.0F;
}
/// @satisfies COMP-005-13
float dotRowQ4K([[maybe_unused]] const std::byte* src, [[maybe_unused]] const float* vec,
    [[maybe_unused]] std::size_t cols) noexcept
{
    return 0.0F;
}
/// @satisfies COMP-005-13
float dotRowQ5K([[maybe_unused]] const std::byte* src, [[maybe_unused]] const float* vec,
    [[maybe_unused]] std::size_t cols) noexcept
{
    return 0.0F;
}
/// @satisfies COMP-005-13
float dotRowQ6K([[maybe_unused]] const std::byte* src, [[maybe_unused]] const float* vec,
    [[maybe_unused]] std::size_t cols) noexcept
{
    return 0.0F;
}
/// @satisfies COMP-005-13
float dotRowQ80([[maybe_unused]] const std::byte* src, [[maybe_unused]] const float* vec,
    [[maybe_unused]] std::size_t cols) noexcept
{
    return 0.0F;
}
/// @satisfies COMP-005-13
void rmsNorm(std::vector<std::byte>& dst, const std::vector<std::byte>& x, const std::vector<std::byte>& weight,
    std::size_t count, float eps) noexcept
{
    x86_64::generic::rmsNorm(dst, x, weight, count, eps);
}
/// @satisfies COMP-005-13
std::uint32_t argmax(
    x86_64::generic::ThreadPool& pool, const std::vector<std::byte>& logits, std::size_t count) noexcept
{
    return x86_64::generic::argmax(pool, logits, count);
}
#endif
} // namespace amd::zen3
