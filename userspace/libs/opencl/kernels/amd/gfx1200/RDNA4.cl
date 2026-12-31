/// @file
/// @brief AMD RDNA 4 (`gfx1200`) Wave32- and WMMA-optimised OpenCL kernel overrides (`REQ-007`, `REQ-008`, `REQ-009`,
/// `REQ-010`, `REQ-011`, `OCL-002`, `OCL-005`).
/// @details Loaded in addition to `generic/` when `CL_DEVICE_VENDOR` / `CL_DEVICE_NAME` identifies AMD `gfx1200`.
///          Uses distinct `herald_amd_gfx1200_*` entry points for Wave32 quantized GEMV, spill-free small-batch
///          MTP verification GEMMs, Split-K FlashDecoding, register-resident batched Gated DeltaNet prefill, and
///          native RDNA 4 `v_wmma_f32_16x16x16_f16` batched prefill GEMMs (`AMD RDNA4 ISA`, `cl_khr_fp16`).

/// @brief Register-only Wave32 butterfly sum reduction via `ds_bpermute` (`AMD RDNA4 ISA`, `OCL-005`).
/// @details Reduces `v` across all 32 lanes of an RDNA 4 Wave32 using five XOR-butterfly
///          `__builtin_amdgcn_ds_bpermute` instructions with zero LDS allocation and zero
///          `barrier(CLK_LOCAL_MEM_FENCE)` synchronisation. Every lane receives the full sum.
/// @param[in] v Per-lane partial accumulator.
/// @return Wave32 sum broadcast to all 32 lanes.
/// @satisfies OCL-005-01
static inline float herald_amd_gfx1200_wave32_sum(float v)
{
    uint lane = (uint)get_local_id(0) & 31u;
    v += as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 16u) << 2), as_int(v)));
    v += as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 8u) << 2), as_int(v)));
    v += as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 4u) << 2), as_int(v)));
    v += as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 2u) << 2), as_int(v)));
    v += as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 1u) << 2), as_int(v)));
    return v;
}

/// @brief Reduce two independent rows of sixteen lanes.
/// @details `OCL-005-24` preserves the ordered butterfly at lanes zero and sixteen.
///          The caller can disable a whole row. Each participating row must have all sixteen lanes active.
/// @param[in] v Partial sum from the current lane.
/// @return The ordered sum in the first lane of each row. Other lanes contain partial results.
/// @satisfies OCL-005-24
static inline float herald_amd_gfx1200_row_lane_zero(float v)
{
    // AMD RDNA4 ISA. For each row shift N, lanes below N read lane + N, identical to lane XOR N.
    v += as_float(__builtin_amdgcn_mov_dpp(as_int(v), 0x108, 15, 15, true));
    v += as_float(__builtin_amdgcn_mov_dpp(as_int(v), 0x104, 15, 15, true));
    v += as_float(__builtin_amdgcn_mov_dpp(as_int(v), 0x102, 15, 15, true));
    v += as_float(__builtin_amdgcn_mov_dpp(as_int(v), 0x101, 15, 15, true));
    return v;
}

/// @brief Reduce one wave for a single consumer in lane zero.
/// @details Preserve the order of the Wave32 butterfly for lane zero only (`OCL-005-11`).
/// @param[in] v Partial sum from each lane of a complete wave.
/// @return The ordered sum in lane zero. Other lanes contain partial results.
/// @satisfies OCL-005-11
static inline float herald_amd_gfx1200_mix_lane_zero(float v)
{
    uint lane = (uint)get_local_id(0) & 31u;
    v += as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 16u) << 2), as_int(v)));
    return herald_amd_gfx1200_row_lane_zero(v);
}

/// @brief Branchless inline helper unpacking two `(scale, min)` pairs for a `Q4_K`/`Q5_K` chunk (`AMD RDNA4 ISA`,
/// `REQ-019`).
/// @details Avoids `when (chunk < 2u)` EXEC-mask divergence across Wave32 lanes (`chunk in [0, 3]`),
///          eliminating a 3.7x slowdown on `2048x2048` `Q4_K`/`Q5_K` GEMVs on RDNA 4 (`gfx1200`).
/// @param[in] blk_scales Pointer to the 12-byte packed scale block (`blk + 4u`).
/// @param[in] chunk Chunk index in `[0, 3]`.
/// @param[out] sc0 Low sub-block 6-bit scale.
/// @param[out] m0 Low sub-block 6-bit min.
/// @param[out] sc1 High sub-block 6-bit scale.
/// @param[out] m1 High sub-block 6-bit min.
/// @satisfies OCL-005-01
static inline void herald_amd_gfx1200_unpack_k4_chunk(
    __global const uchar* blk_scales, uint chunk, uint* sc0, uint* m0, uint* sc1, uint* m1)
{
    __global const uint* sc_u = (__global const uint*)blk_scales;
    uint s0                   = sc_u[0];
    uint s1                   = sc_u[1];
    uint s2                   = sc_u[2];
    // Branchless selection avoids Wave32 EXEC-mask splitting inside the inner block loop.
    uint is_hi = chunk >> 1;
    uint sh_lo = (chunk & 1u) * 16u;
    uint s0_lo = s0 >> sh_lo;
    uint s1_lo = s1 >> sh_lo;
    uint s2_hi = s2 >> sh_lo;
    uint sc0_a = s0_lo & 63u;
    uint m0_a  = s1_lo & 63u;
    uint sc1_a = (s0_lo >> 8) & 63u;
    uint m1_a  = (s1_lo >> 8) & 63u;
    uint sc0_b = (s2_hi & 0x0Fu) | (((s0_lo >> 6) & 3u) << 4);
    uint m0_b  = ((s2_hi >> 4) & 0x0Fu) | (((s1_lo >> 6) & 3u) << 4);
    uint sc1_b = ((s2_hi >> 8) & 0x0Fu) | (((s0_lo >> 14) & 3u) << 4);
    uint m1_b  = ((s2_hi >> 12) & 0x0Fu) | (((s1_lo >> 14) & 3u) << 4);
    *sc0       = is_hi ? sc0_b : sc0_a;
    *m0        = is_hi ? m0_b : m0_a;
    *sc1       = is_hi ? sc1_b : sc1_a;
    *m1        = is_hi ? m1_b : m1_a;
}

/// @brief 2-wave, 2-row/wave `Q4_K` matrix-vector product `dst = weights * vec` (`REQ-008`, `REQ-009`, `OCL-002`).
/// @details Launch `global = ceil(rows/4)*64, local = 64`. Each Wave32 processes two output rows sharing the
///          `vload4` activation vector and `sum_lo`/`sum_hi` sums, with register-only `ds_bpermute` reduction.
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major `Q4_K` weight tensor (`rows * (cols / 256) * 144` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `256`).
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @satisfies OCL-005-01
__kernel void herald_amd_gfx1200_matvec_q4_k(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    uint lid = (uint)get_local_id(0);
    uint wid = lid >> 5;
    uint l   = lid & 31u;
    uint r0  = (uint)get_group_id(0) * 4u + wid * 2u;
    if (r0 >= rows) {
        return;
    }
    uint chunk                = l >> 3;
    uint sub                  = (l & 7u) * 4u;
    uint bpr                  = cols / 256u;
    size_t row_bytes          = (size_t)bpr * 144u;
    __global const uchar* rp0 = weights + (size_t)r0 * row_bytes;
    __global const uchar* rp1 = (r0 + 1u < rows) ? (rp0 + row_bytes) : rp0;
    float acc0                = 0.0f;
    float acc1                = 0.0f;

    for (uint b = 0u; b < bpr; ++b) {
        uint v_off   = b * 256u + chunk * 64u + sub;
        float4 vlo   = vload4(0, vec + v_off);
        float4 vhi   = vload4(0, vec + v_off + 32u);
        float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
        size_t boff  = (size_t)b * 144u;
        {
            __global const uchar* blk = rp0 + boff;
            float d                   = vload_half(0, (__global const half*)blk);
            float dmin                = vload_half(1, (__global const half*)blk);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint q4w   = ((__global const uint*)(blk + 16u))[l];
            float4 wlo = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
                (float)((q4w >> 24) & 0x0Fu));
            float4 whi = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu),
                (float)((q4w >> 20) & 0x0Fu), (float)((q4w >> 28) & 0x0Fu));
            acc0       = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc0));
            acc0       = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc0));
        }
        {
            __global const uchar* blk = rp1 + boff;
            float d                   = vload_half(0, (__global const half*)blk);
            float dmin                = vload_half(1, (__global const half*)blk);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint q4w   = ((__global const uint*)(blk + 16u))[l];
            float4 wlo = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
                (float)((q4w >> 24) & 0x0Fu));
            float4 whi = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu),
                (float)((q4w >> 20) & 0x0Fu), (float)((q4w >> 28) & 0x0Fu));
            acc1       = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc1));
            acc1       = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc1));
        }
    }
    acc0 = herald_amd_gfx1200_wave32_sum(acc0);
    acc1 = herald_amd_gfx1200_wave32_sum(acc1);
    if (l == 0u) {
        dst[r0] = acc0;
        if (r0 + 1u < rows) {
            dst[r0 + 1u] = acc1;
        }
    }
}

/// @brief 2-wave, 2-row/wave `Q5_K` matrix-vector product `dst = weights * vec` (`REQ-008`, `REQ-009`, `OCL-002`).
/// @details Launch `global = ceil(rows/4)*64, local = 64`. Each Wave32 processes two output rows sharing the
///          `vload4` activation vector and `sum_lo`/`sum_hi` sums, with register-only `ds_bpermute` reduction.
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major `Q5_K` weight tensor (`rows * (cols / 256) * 176` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `256`).
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @satisfies OCL-005-01
__kernel void herald_amd_gfx1200_matvec_q5_k(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    uint lid = (uint)get_local_id(0);
    uint wid = lid >> 5;
    uint l   = lid & 31u;
    uint r0  = (uint)get_group_id(0) * 4u + wid * 2u;
    if (r0 >= rows) {
        return;
    }
    uint chunk                = l >> 3;
    uint l8                   = l & 7u;
    uint sub                  = l8 * 4u;
    uint sh0                  = chunk * 2u;
    uint sh1                  = sh0 + 1u;
    uint bpr                  = cols / 256u;
    size_t row_bytes          = (size_t)bpr * 176u;
    __global const uchar* rp0 = weights + (size_t)r0 * row_bytes;
    __global const uchar* rp1 = (r0 + 1u < rows) ? (rp0 + row_bytes) : rp0;
    float acc0                = 0.0f;
    float acc1                = 0.0f;
    for (uint b = 0u; b < bpr; ++b) {
        uint v_off   = b * 256u + chunk * 64u + sub;
        float4 vlo   = vload4(0, vec + v_off);
        float4 vhi   = vload4(0, vec + v_off + 32u);
        float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
        size_t boff  = (size_t)b * 176u;
        {
            __global const uchar* blk = rp0 + boff;
            float d                   = vload_half(0, (__global const half*)blk);
            float dmin                = vload_half(1, (__global const half*)blk);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint qhw   = ((__global const uint*)(blk + 16u))[l8];
            uint qlw   = ((__global const uint*)(blk + 48u))[l];
            float4 wlo = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
                (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
            float4 whi = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
                (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
            acc0       = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc0));
            acc0       = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc0));
        }
        {
            __global const uchar* blk = rp1 + boff;
            float d                   = vload_half(0, (__global const half*)blk);
            float dmin                = vload_half(1, (__global const half*)blk);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint qhw   = ((__global const uint*)(blk + 16u))[l8];
            uint qlw   = ((__global const uint*)(blk + 48u))[l];
            float4 wlo = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
                (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
            float4 whi = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
                (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
            acc1       = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc1));
            acc1       = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc1));
        }
    }
    acc0 = herald_amd_gfx1200_wave32_sum(acc0);
    acc1 = herald_amd_gfx1200_wave32_sum(acc1);
    if (l == 0u) {
        dst[r0] = acc0;
        if (r0 + 1u < rows) {
            dst[r0 + 1u] = acc1;
        }
    }
}

/// @brief Computes dequantized `Q6_K` matrix-vector product `dst = weights * vec` (`REQ-008`, `REQ-009`, `OCL-002`).
/// @details One 32-lane workgroup computes one output row (`global = rows * 32, local = 32`).
///          Uses 4-element-per-lane coalesced `vload4` on `uchar` `ql`/`qh` (1-byte alignment safe
///          for 210-byte `Q6_K` blocks per OpenCL C 1.2 §6.12.7), `vload4` FP32 activations, `dot()`,
///          and register-only `ds_bpermute` Wave32 reduction with zero LDS.
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major `Q6_K` weight tensor (`rows * (cols / 256) * 210` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `256`).
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @satisfies OCL-005-01
__kernel void herald_amd_gfx1200_matvec_q6_k(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l                        = (uint)get_local_id(0);
    uint n                        = l >> 4;
    uint pair                     = (l >> 3) & 1u;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint is                       = l8 >> 2;
    uint sh_lo                    = pair * 2u;
    uint sh_hi                    = sh_lo + 4u;
    uint sc_base                  = n * 8u + is + pair * 2u;
    uint blocks_per_row           = cols / 256u;
    float acc                     = 0.0f;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)blocks_per_row * 210u);
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 210u;
        __global const char* sc   = (__global const char*)(blk + 192u);
        // Byte offset 208 corresponds to half-element index 104 (OpenCL C 1.2 §6.12.7).
        float d    = vload_half(104, (__global const half*)blk);
        float d_lo = d * (float)sc[sc_base];
        float d_hi = d * (float)sc[sc_base + 4u];
        uchar4 ql4 = vload4(0, blk + n * 64u + pair * 32u + sub);
        uchar4 qh4 = vload4(0, blk + 128u + n * 32u + sub);
        float4 wlo = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
        float4 whi = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
        uint v_off = b * 256u + n * 128u + pair * 32u + sub;
        float4 vlo = vload4(0, vec + v_off);
        float4 vhi = vload4(0, vec + v_off + 64u);
        acc        = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), acc));
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[r] = acc;
    }
}

/// @brief Project two adjacent output rows using one complete wave.
/// @details Preserve lane and block order for output and vocabulary pairs (`OCL-005-13`, OpenCL C 1.2 section 6.12.7).
/// @param[out] dst Output vector with one float per row.
/// @param[in] weights Packed rows of 64 or 128 blocks with 34 bytes per block.
/// @param[in] vec Input vector with one float per column.
/// @param[in] rows Output height of 2048 or vocabulary partition height of 99328, 124160 or 148992.
/// @param[in] cols Input width of 4096 for output or 2048 for vocabulary.
/// @satisfies OCL-005-13
__kernel void herald_amd_gfx1200_output_pair(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    size_t pair     = get_group_id(0);
    bool output     = rows == 2048u && cols == 4096u;
    bool vocabulary = (rows == 99328u || rows == 124160u || rows == 148992u) && cols == 2048u;
    if ((!output && !vocabulary) || get_local_size(0) != 32u || pair >= rows / 2u) {
        return;
    }
    uint lane  = (uint)get_local_id(0);
    uint sub   = (lane & 7u) * 4u;
    uint first = lane >> 3;
    // OCL-005-13. Each lane visits one of four blocks per iteration in both adjacent rows.
    uint iterations           = output ? 32u : 16u;
    uint row_bytes            = iterations * 4u * 34u;
    __global const uchar* row = weights + pair * 2u * row_bytes + first * 34u;
    __global const float* x   = vec + lane * 4u;
    float a                   = 0.0f;
    float b                   = 0.0f;
    // Each quad stays within one eight-lane block. Lane j supplies both row scales for iteration j.
    // RDNA4 quad_perm repeats the two-bit selector in every field. Keep all lanes active.
    for (uint base = 0u; base < iterations; base += 4u) {
        __global const uchar* scale = row + (base + (lane & 3u)) * 136u;
        ushort2 pair_bits = (ushort2)(*(__global const ushort*)scale, *(__global const ushort*)(scale + row_bytes));
        int bits          = as_int(pair_bits);
        int scales[4]     = { __builtin_amdgcn_mov_dpp(bits, 0x00, 15, 15, true),
            __builtin_amdgcn_mov_dpp(bits, 0x55, 15, 15, true), __builtin_amdgcn_mov_dpp(bits, 0xaa, 15, 15, true),
            __builtin_amdgcn_mov_dpp(bits, 0xff, 15, 15, true) };
#pragma unroll 4
        for (uint j = 0u; j < 4u; ++j) {
            uint i                  = base + j;
            float2 d                = vload_half2(0, (__private const half*)&scales[j]);
            float4 v                = vload4(0, x + i * 128u);
            __global const uchar* p = row + i * 136u;
            __global const uchar* q = p + row_bytes;
            ushort2 pa              = vload2(0, (__global const ushort*)(p + 2u + sub));
            ushort2 pb              = vload2(0, (__global const ushort*)(q + 2u + sub));
            float4 wa = (float4)((float)(char)(pa.x & 0xFFu), (float)(char)(pa.x >> 8), (float)(char)(pa.y & 0xFFu),
                (float)(char)(pa.y >> 8));
            float4 wb = (float4)((float)(char)(pb.x & 0xFFu), (float)(char)(pb.x >> 8), (float)(char)(pb.y & 0xFFu),
                (float)(char)(pb.y >> 8));
            a         = fma(d.x, dot(wa, v), a);
            b         = fma(d.y, dot(wb, v), b);
        }
    }
    a = herald_amd_gfx1200_mix_lane_zero(a);
    b = herald_amd_gfx1200_mix_lane_zero(b);
    if (lane == 0u) {
        dst[pair * 2u]      = a;
        dst[pair * 2u + 1u] = b;
    }
}

/// @brief Accumulate sixteen ordered four-element products per work item.
/// @details Each group of eight items consumes one block per step. Two quartets broadcast the same scales.
///          Preserve the original block order and alignment (OCL-005-16, OpenCL C 1.2 section 6.12.7).
/// @param[in] row Packed row containing sixteen times stride blocks.
/// @param[in] vec Input vector with 32 floats per packed block.
/// @param[in] item Lane in a tall row or local index in a split row.
/// @param[in] stride Block increment of four for one wave or sixteen for four waves.
/// @return Ordered partial sum before the lane-zero reduction.
/// @satisfies OCL-005-16
static inline float herald_amd_gfx1200_q80_accumulate16(
    __global const uchar* row, __global const float* vec, uint item, uint stride)
{
    uint sub                    = (item & 7u) * 4u;
    __global const uchar* start = row + (item >> 3) * 34u;
    float sum                   = 0.0f;
    // Each quartet stays within one eight-lane block. Lane j supplies the scale for iteration j.
    // RDNA4 quad_perm repeats a two-bit selector across all four destination lanes.
    // OCL-005-16. Pair adjacent scale groups so loads can overlap without reordering the sixteen products.
#pragma unroll 2
    for (uint base = 0u; base < 16u; base += 4u) {
        __global const uchar* scale = start + (base + (item & 3u)) * (stride * 34u);
        int bits                    = as_int(vload_half(0, (__global const half*)scale));
        int scales[4]               = { __builtin_amdgcn_mov_dpp(bits, 0x00, 15, 15, true),
            __builtin_amdgcn_mov_dpp(bits, 0x55, 15, 15, true), __builtin_amdgcn_mov_dpp(bits, 0xaa, 15, 15, true),
            __builtin_amdgcn_mov_dpp(bits, 0xff, 15, 15, true) };
#pragma unroll 4
        for (uint j = 0u; j < 4u; ++j) {
            uint i                      = base + j;
            float d                     = as_float(scales[j]);
            __global const uchar* block = start + i * (stride * 34u);
            float4 v                    = vload4(0, vec + item * 4u + i * (stride * 32u));
            ushort2 p                   = vload2(0, (__global const ushort*)(block + 2u + sub));
            float4 w = (float4)((float)(char)(p.x & 0xFFu), (float)(char)(p.x >> 8), (float)(char)(p.y & 0xFFu),
                (float)(char)(p.y >> 8));
            sum      = fma(d, dot(w, v), sum);
        }
    }
    return sum;
}

/// @brief Project a 2048-element vector onto attention or recurrent rows.
/// @details Keep two independent waves per group and the ordered lane-zero sum (OCL-005-01, OCL-005-11).
///          Each lane reads four signed bytes per block with two-byte alignment (OpenCL C 1.2 section 6.12.7).
/// @param[out] dst Output vector of one float per row.
/// @param[in] weights Packed rows of 64 blocks with 34 bytes per block.
/// @param[in] vec Input vector of 2048 floats.
/// @param[in] rows Output height of 8192 or 12288.
/// @param[in] cols Required input width of 2048.
/// @satisfies OCL-005-01
__kernel void herald_amd_gfx1200_tall_q8_0(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    uint lane  = (uint)get_local_id(0) & 31u;
    size_t row = get_global_id(0) >> 5;
    if ((rows != 8192u && rows != 12288u) || cols != 2048u || get_local_size(0) != 64u || row >= rows) {
        return;
    }
    float sum = herald_amd_gfx1200_q80_accumulate16(weights + row * 2176u, vec, lane, 4u);
    sum       = herald_amd_gfx1200_mix_lane_zero(sum);
    if (lane == 0u) {
        dst[row] = sum;
    }
}

/// @brief Compute a packed `Q8_0` matrix-vector product with Wave32 reductions.
/// @details Use two independent waves per 64-item group for selected tall projections under `OCL-005-01`.
///          Each wave keeps the original lane order and 2-byte aligned loads (OpenCL C 1.2 §6.12.7).
///          A 32-item group handles four rows for 512 columns and at least 1024 rows, otherwise two.
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major `Q8_0` weight tensor (`rows * (cols / 32) * 34` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `32`).
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `32`).
/// @satisfies OCL-005-01
__kernel void herald_amd_gfx1200_matvec_q8_0(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    uint l              = (uint)get_local_id(0) & 31u;
    uint blk_lane       = l >> 3;
    uint sub            = (l & 7u) * 4u;
    uint blocks_per_row = cols / 32u;

    if (cols == 512u && rows >= 1024u) {
        uint r0 = (uint)get_group_id(0) * 4u;
        if (r0 >= rows) {
            return;
        }
        size_t row_stride         = 16u * 34u;
        bool has1                 = (r0 + 1u < rows);
        bool has2                 = (r0 + 2u < rows);
        bool has3                 = (r0 + 3u < rows);
        __global const uchar* rp0 = weights + (size_t)r0 * row_stride;
        __global const uchar* rp1 = has1 ? (rp0 + row_stride) : rp0;
        __global const uchar* rp2 = has2 ? (rp0 + row_stride * 2u) : rp0;
        __global const uchar* rp3 = has3 ? (rp0 + row_stride * 3u) : rp0;
        float acc0                = 0.0f;
        float acc1                = 0.0f;
        float acc2                = 0.0f;
        float acc3                = 0.0f;

        for (uint b = blk_lane; b < 16u; b += 4u) {
            float4 v4   = vload4(0, vec + b * 32u + sub);
            size_t boff = (size_t)b * 34u;
            {
                __global const uchar* blk = rp0 + boff;
                float d                   = vload_half(0, (__global const half*)blk);
                ushort2 p                 = vload2(0, (__global const ushort*)(blk + 2u + sub));
                float4 w = (float4)((float)(char)(p.x & 0xFFu), (float)(char)(p.x >> 8), (float)(char)(p.y & 0xFFu),
                    (float)(char)(p.y >> 8));
                acc0     = fma(d, dot(w, v4), acc0);
            }
            if (has1) {
                __global const uchar* blk = rp1 + boff;
                float d                   = vload_half(0, (__global const half*)blk);
                ushort2 p                 = vload2(0, (__global const ushort*)(blk + 2u + sub));
                float4 w = (float4)((float)(char)(p.x & 0xFFu), (float)(char)(p.x >> 8), (float)(char)(p.y & 0xFFu),
                    (float)(char)(p.y >> 8));
                acc1     = fma(d, dot(w, v4), acc1);
            }
            if (has2) {
                __global const uchar* blk = rp2 + boff;
                float d                   = vload_half(0, (__global const half*)blk);
                ushort2 p                 = vload2(0, (__global const ushort*)(blk + 2u + sub));
                float4 w = (float4)((float)(char)(p.x & 0xFFu), (float)(char)(p.x >> 8), (float)(char)(p.y & 0xFFu),
                    (float)(char)(p.y >> 8));
                acc2     = fma(d, dot(w, v4), acc2);
            }
            if (has3) {
                __global const uchar* blk = rp3 + boff;
                float d                   = vload_half(0, (__global const half*)blk);
                ushort2 p                 = vload2(0, (__global const ushort*)(blk + 2u + sub));
                float4 w = (float4)((float)(char)(p.x & 0xFFu), (float)(char)(p.x >> 8), (float)(char)(p.y & 0xFFu),
                    (float)(char)(p.y >> 8));
                acc3     = fma(d, dot(w, v4), acc3);
            }
        }
        acc0 = herald_amd_gfx1200_wave32_sum(acc0);
        if (l == 0u) {
            dst[r0] = acc0;
        }
        if (has1) {
            acc1 = herald_amd_gfx1200_wave32_sum(acc1);
            if (l == 0u) {
                dst[r0 + 1u] = acc1;
            }
        }
        if (has2) {
            acc2 = herald_amd_gfx1200_wave32_sum(acc2);
            if (l == 0u) {
                dst[r0 + 2u] = acc2;
            }
        }
        if (has3) {
            acc3 = herald_amd_gfx1200_wave32_sum(acc3);
            if (l == 0u) {
                dst[r0 + 3u] = acc3;
            }
        }
        return;
    }

    // OCL-005-01. Two independent waves cover adjacent rows without changing lane arithmetic.
    bool single_row = get_local_size(0) == 64u;
    uint r0         = single_row ? (uint)get_global_id(0) >> 5 : (uint)get_group_id(0) * 2u;
    if (r0 >= rows) {
        return;
    }
    uint r1                        = r0 + 1u;
    bool has_r1                    = !single_row && (r1 < rows);
    float acc0                     = 0.0f;
    float acc1                     = 0.0f;
    __global const uchar* row_ptr0 = weights + ((size_t)r0 * (size_t)blocks_per_row * 34u);
    __global const uchar* row_ptr1 = weights + ((size_t)(has_r1 ? r1 : r0) * (size_t)blocks_per_row * 34u);

    // Process 4 Q8_0 blocks per Wave32 iteration; share v4 across two adjacent output rows.
    for (uint b = blk_lane; b < blocks_per_row; b += 4u) {
        float4 v4                  = vload4(0, vec + b * 32u + sub);
        __global const uchar* blk0 = row_ptr0 + (size_t)b * 34u;
        float d0                   = vload_half(0, (__global const half*)blk0);
        ushort2 p0                 = vload2(0, (__global const ushort*)(blk0 + 2u + sub));
        float4 w0 = (float4)((float)(char)(p0.x & 0xFFu), (float)(char)(p0.x >> 8), (float)(char)(p0.y & 0xFFu),
            (float)(char)(p0.y >> 8));
        acc0      = fma(d0, dot(w0, v4), acc0);

        if (has_r1) {
            __global const uchar* blk1 = row_ptr1 + (size_t)b * 34u;
            float d1                   = vload_half(0, (__global const half*)blk1);
            ushort2 p1                 = vload2(0, (__global const ushort*)(blk1 + 2u + sub));
            float4 w1 = (float4)((float)(char)(p1.x & 0xFFu), (float)(char)(p1.x >> 8), (float)(char)(p1.y & 0xFFu),
                (float)(char)(p1.y >> 8));
            acc1      = fma(d1, dot(w1, v4), acc1);
        }
    }
    acc0 = herald_amd_gfx1200_wave32_sum(acc0);
    if (l == 0u) {
        dst[r0] = acc0;
    }
    if (has_r1) {
        acc1 = herald_amd_gfx1200_wave32_sum(acc1);
        if (l == 0u) {
            dst[r1] = acc1;
        }
    }
}

/// @brief Computes split-K `Q8_0` matrix-vector product `dst = weights * vec` for very small-row GEMVs (`REQ-008`,
/// `REQ-019`, `OCL-005`).
/// @details Uses 4 cooperating Wave32s (128 threads) per output row (`global = rows * 128, local = 128`)
///          sweeping 16 `Q8_0` blocks per iteration with 2-byte-aligned `ushort2` loads to saturate
///          memory bandwidth when `rows <= 320 && cols >= 2048` (such as `hc_attn_down_inject [260x8192]`).
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major `Q8_0` weight tensor (`rows * (cols / 32) * 34` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `32`).
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `32`).
/// @satisfies OCL-005-16
/// @satisfies OCL-005-11
__kernel void herald_amd_gfx1200_matvec_q8_0_splitk(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    size_t r = get_group_id(0);
    if (r >= rows || get_local_size(0) != 128u) {
        return;
    }
    uint lid                      = (uint)get_local_id(0);
    uint wave                     = lid >> 5;
    uint lane                     = lid & 31u;
    uint blk_lane                 = (wave << 2) | (lane >> 3);
    uint sub                      = (lane & 7u) * 4u;
    uint blocks_per_row           = cols / 32u;
    float acc                     = 0.0f;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)blocks_per_row * 34u);
    __local float wave_sums[4];

    // All four waves reach the same barrier. Keep the variable-length loop for other shapes.
    if (rows == 260u && cols == 8192u) {
        acc = herald_amd_gfx1200_q80_accumulate16(row_ptr, vec, lid, 16u);
    } else {
        for (uint b = blk_lane; b < blocks_per_row; b += 16u) {
            __global const uchar* blk = row_ptr + (size_t)b * 34u;
            float d                   = vload_half(0, (__global const half*)blk);
            ushort2 p                 = vload2(0, (__global const ushort*)(blk + 2u + sub));
            float4 w4 = (float4)((float)(char)(p.x & 0xFFu), (float)(char)(p.x >> 8), (float)(char)(p.y & 0xFFu),
                (float)(char)(p.y >> 8));
            float4 v4 = vload4(0, vec + b * 32u + sub);
            acc       = fma(d, dot(w4, v4), acc);
        }
    }
    acc = herald_amd_gfx1200_mix_lane_zero(acc);
    if (lane == 0u) {
        wave_sums[wave] = acc;
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lid == 0u) {
        dst[r] = (wave_sums[0] + wave_sums[1]) + (wave_sums[2] + wave_sums[3]);
    }
}

/// @brief Wave32 RDNA 4 fused `Q8_0` gate+up+SiLU*mul MLP step sharing activation loads (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details One 32-lane Wave32 computes one output row (`global = rows * 32, local = 32`) with zero LDS
///          and zero barriers, reusing `vload4` activations across both `gate` and `up` `Q8_0` blocks
///          loaded via 2-byte-aligned `ushort2` reads.
/// @param[out] dst Output hidden vector of length `rows` floats.
/// @param[in] gate_weights Row-major `Q8_0` gate projection (`rows * (cols / 32) * 34` bytes).
/// @param[in] up_weights Row-major `Q8_0` up projection (`rows * (cols / 32) * 34` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `32`).
/// @param[in] rows Number of intermediate MLP rows.
/// @param[in] cols Inner hidden dimension (must be a multiple of `32`).
/// @satisfies OCL-005-01
__kernel void herald_amd_gfx1200_fused_swiglu_q8_0(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l              = (uint)get_local_id(0);
    uint blk_lane       = l >> 3;
    uint sub            = (l & 7u) * 4u;
    uint blocks_per_row = cols / 32u;
    float acc_g         = 0.0f;
    float acc_u         = 0.0f;

    __global const uchar* gp = gate_weights + ((size_t)r * (size_t)blocks_per_row * 34u);
    __global const uchar* up = up_weights + ((size_t)r * (size_t)blocks_per_row * 34u);
    for (uint b = blk_lane; b < blocks_per_row; b += 4u) {
        float4 v4                = vload4(0, vec + b * 32u + sub);
        __global const uchar* gb = gp + (size_t)b * 34u;
        float d_g                = vload_half(0, (__global const half*)gb);
        ushort2 pg               = vload2(0, (__global const ushort*)(gb + 2u + sub));
        float4 w4_g = (float4)((float)(char)(pg.x & 0xFFu), (float)(char)(pg.x >> 8), (float)(char)(pg.y & 0xFFu),
            (float)(char)(pg.y >> 8));
        acc_g       = fma(d_g, dot(w4_g, v4), acc_g);

        __global const uchar* ub = up + (size_t)b * 34u;
        float d_u                = vload_half(0, (__global const half*)ub);
        ushort2 pu               = vload2(0, (__global const ushort*)(ub + 2u + sub));
        float4 w4_u = (float4)((float)(char)(pu.x & 0xFFu), (float)(char)(pu.x >> 8), (float)(char)(pu.y & 0xFFu),
            (float)(char)(pu.y >> 8));
        acc_u       = fma(d_u, dot(w4_u, v4), acc_u);
    }
    acc_g = herald_amd_gfx1200_wave32_sum(acc_g);
    acc_u = herald_amd_gfx1200_wave32_sum(acc_u);
    if (l == 0u) {
        dst[r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

/// @brief Wave32 RDNA 4 override for row-major FP32 matrix-vector product `dst = weights * vec` (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details One 32-lane Wave32 computes one output row (`global = rows * 32, local = 32`) with zero LDS
///          and zero barriers. The 256 by 2048 router retains sixteen ordered dot products per lane.
///          Only lane zero consumes the final sum (OCL-005-20).
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major matrix of shape `[rows, cols]` floats.
/// @param[in] vec Input vector of length `cols` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (columns per row).
/// @satisfies OCL-005-01
/// @satisfies OCL-005-20
__kernel void herald_amd_gfx1200_matvec_f32(
    __global float* dst, __global const float* weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l            = (uint)get_local_id(0);
    size_t row_offset = (size_t)r * (size_t)cols;
    float acc         = 0.0f;

    if (rows == 256u && cols == 2048u) {
        // OCL-005-20. Expose independent loads without splitting the FP32 accumulator.
        __global const float4* w4 = (__global const float4*)weights + r * 512u;
        __global const float4* v4 = (__global const float4*)vec;
#pragma unroll 4
        for (uint i = 0u; i < 16u; ++i) {
            uint c = l + 32u * i;
            acc += dot(w4[c], v4[c]);
        }
    } else if ((cols & 3u) == 0u) {
        uint cols4                = cols >> 2;
        __global const float4* w4 = (__global const float4*)(weights + row_offset);
        __global const float4* v4 = (__global const float4*)vec;
        for (uint c = l; c < cols4; c += 32u) {
            acc += dot(w4[c], v4[c]);
        }
    } else {
        for (uint c = l; c < cols; c += 32u) {
            acc = fma(weights[row_offset + c], vec[c], acc);
        }
    }
    acc = herald_amd_gfx1200_mix_lane_zero(acc);
    if (l == 0u) {
        dst[r] = acc;
    }
}

/// @brief Split-K Wave32 RDNA 4 override for tiny-row FP32 matrix-vector products (`rows < 64`, `REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details Uses 4 Wave32s (128 threads) per output row (`global = rows * 128, local = 128`), `float4`
///          vectorized reads, register-only `ds_bpermute` intra-wave reduction, and a single 4-float
///          cross-wave LDS barrier (such as `sharedGateScalar [1x2048]`).
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major matrix of shape `[rows, cols]` floats.
/// @param[in] vec Input vector of length `cols` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (columns per row).
/// @satisfies OCL-005-01
__kernel void herald_amd_gfx1200_matvec_f32_splitk(
    __global float* dst, __global const float* weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint lid          = (uint)get_local_id(0);
    uint wave         = lid >> 5;
    uint lane         = lid & 31u;
    size_t row_offset = (size_t)r * (size_t)cols;
    float acc         = 0.0f;
    __local float wave_sums[4];

    if ((cols & 3u) == 0u) {
        uint cols4                = cols >> 2;
        __global const float4* w4 = (__global const float4*)(weights + row_offset);
        __global const float4* v4 = (__global const float4*)vec;
        for (uint c = lid; c < cols4; c += 128u) {
            acc += dot(w4[c], v4[c]);
        }
    } else {
        for (uint c = lid; c < cols; c += 128u) {
            acc = fma(weights[row_offset + c], vec[c], acc);
        }
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (lane == 0u) {
        wave_sums[wave] = acc;
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lid == 0u) {
        dst[r] = (wave_sums[0] + wave_sums[1]) + (wave_sums[2] + wave_sums[3]);
    }
}

/// @brief Computes fused `Q4_K` SwiGLU MLP projection `dst = silu(gate * vec) * (up * vec)` (`REQ-009`, `OCL-002`).
/// @details Processes both `gate_weights` and `up_weights` in a single 32-lane workgroup per row
///          (`global = rows * 32, local = 32`), reusing the `vload4` activation reads across both
///          matrices and avoiding global materialization of the intermediate `gate`/`up` vectors.
/// @param[out] dst Output hidden vector of length `rows` floats.
/// @param[in] gate_weights Row-major `Q4_K` gate projection (`rows * (cols / 256) * 144` bytes).
/// @param[in] up_weights Row-major `Q4_K` up projection (`rows * (cols / 256) * 144` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `256`).
/// @param[in] rows Number of intermediate MLP rows.
/// @param[in] cols Inner hidden dimension (must be a multiple of `256`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_fused_swiglu_q4_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l              = (uint)get_local_id(0);
    uint chunk          = l >> 3;
    uint sub            = (l & 7u) * 4u;
    uint blocks_per_row = cols / 256u;
    float acc_g         = 0.0f;
    float acc_u         = 0.0f;

    __global const uchar* gp = gate_weights + ((size_t)r * (size_t)blocks_per_row * 144u);
    __global const uchar* up = up_weights + ((size_t)r * (size_t)blocks_per_row * 144u);
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gb = gp + (size_t)b * 144u;
        __global const uchar* ub = up + (size_t)b * 144u;
        // Load activations once and share across both gate and up super-block dot products.
        uint v_off   = b * 256u + chunk * 64u + sub;
        float4 vlo   = vload4(0, vec + v_off);
        float4 vhi   = vload4(0, vec + v_off + 32u);
        float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;

        {
            float d    = vload_half(0, (__global const half*)gb);
            float dmin = vload_half(1, (__global const half*)gb);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(gb + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint q4w   = ((__global const uint*)(gb + 16u))[l];
            float4 wlo = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
                (float)((q4w >> 24) & 0x0Fu));
            float4 whi = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu),
                (float)((q4w >> 20) & 0x0Fu), (float)((q4w >> 28) & 0x0Fu));
            acc_g      = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc_g));
            acc_g      = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc_g));
        }

        {
            float d    = vload_half(0, (__global const half*)ub);
            float dmin = vload_half(1, (__global const half*)ub);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(ub + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint q4w   = ((__global const uint*)(ub + 16u))[l];
            float4 wlo = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
                (float)((q4w >> 24) & 0x0Fu));
            float4 whi = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu),
                (float)((q4w >> 20) & 0x0Fu), (float)((q4w >> 28) & 0x0Fu));
            acc_u      = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc_u));
            acc_u      = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc_u));
        }
    }
    acc_g = herald_amd_gfx1200_wave32_sum(acc_g);
    acc_u = herald_amd_gfx1200_wave32_sum(acc_u);
    if (l == 0u) {
        dst[r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

/// @brief Wave32 RDNA 4 fused `Q5_K` gate+up+SiLU*mul MLP step sharing activation loads (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details One 32-lane workgroup computes one output row with zero LDS and `ds_bpermute` reduction.
/// @param[out] dst Output hidden vector of length `rows` floats.
/// @param[in] gate_weights Row-major `Q5_K` gate projection (`rows * (cols / 256) * 176` bytes).
/// @param[in] up_weights Row-major `Q5_K` up projection (`rows * (cols / 256) * 176` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `256`).
/// @param[in] rows Number of intermediate MLP rows.
/// @param[in] cols Inner hidden dimension (must be a multiple of `256`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_fused_swiglu_q5_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l              = (uint)get_local_id(0);
    uint chunk          = l >> 3;
    uint l8             = l & 7u;
    uint sub            = l8 * 4u;
    uint sh0            = chunk * 2u;
    uint sh1            = sh0 + 1u;
    uint blocks_per_row = cols / 256u;
    float acc_g         = 0.0f;
    float acc_u         = 0.0f;

    __global const uchar* gp = gate_weights + ((size_t)r * (size_t)blocks_per_row * 176u);
    __global const uchar* up = up_weights + ((size_t)r * (size_t)blocks_per_row * 176u);
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gb = gp + (size_t)b * 176u;
        __global const uchar* ub = up + (size_t)b * 176u;
        uint v_off               = b * 256u + chunk * 64u + sub;
        float4 vlo               = vload4(0, vec + v_off);
        float4 vhi               = vload4(0, vec + v_off + 32u);
        float sum_lo             = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi             = vhi.x + vhi.y + vhi.z + vhi.w;

        {
            float d    = vload_half(0, (__global const half*)gb);
            float dmin = vload_half(1, (__global const half*)gb);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(gb + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint qhw   = ((__global const uint*)(gb + 16u))[l8];
            uint qlw   = ((__global const uint*)(gb + 48u))[l];
            float4 wlo = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
                (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
            float4 whi = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
                (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
            acc_g      = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc_g));
            acc_g      = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc_g));
        }

        {
            float d    = vload_half(0, (__global const half*)ub);
            float dmin = vload_half(1, (__global const half*)ub);
            uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(ub + 4u, chunk, &sc0, &m0, &sc1, &m1);
            uint qhw   = ((__global const uint*)(ub + 16u))[l8];
            uint qlw   = ((__global const uint*)(ub + 48u))[l];
            float4 wlo = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
                (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
                (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
            float4 whi = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
                (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
                (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
            acc_u      = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc_u));
            acc_u      = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc_u));
        }
    }
    acc_g = herald_amd_gfx1200_wave32_sum(acc_g);
    acc_u = herald_amd_gfx1200_wave32_sum(acc_u);
    if (l == 0u) {
        dst[r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

/// @brief Wave32 RDNA 4 fused `Q6_K` gate+up+SiLU*mul MLP step sharing activation loads (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details One 32-lane workgroup computes one output row with zero LDS and `ds_bpermute` reduction.
/// @param[out] dst Output hidden vector of length `rows` floats.
/// @param[in] gate_weights Row-major `Q6_K` gate projection (`rows * (cols / 256) * 210` bytes).
/// @param[in] up_weights Row-major `Q6_K` up projection (`rows * (cols / 256) * 210` bytes).
/// @param[in] vec Input FP32 activation vector of length `cols` floats (`cols` multiple of `256`).
/// @param[in] rows Number of intermediate MLP rows.
/// @param[in] cols Inner hidden dimension (must be a multiple of `256`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_fused_swiglu_q6_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l              = (uint)get_local_id(0);
    uint n              = l >> 4;
    uint pair           = (l >> 3) & 1u;
    uint l8             = l & 7u;
    uint sub            = l8 * 4u;
    uint is             = l8 >> 2;
    uint sh_lo          = pair * 2u;
    uint sh_hi          = sh_lo + 4u;
    uint sc_base        = n * 8u + is + pair * 2u;
    uint blocks_per_row = cols / 256u;
    float acc_g         = 0.0f;
    float acc_u         = 0.0f;

    __global const uchar* gp = gate_weights + ((size_t)r * (size_t)blocks_per_row * 210u);
    __global const uchar* up = up_weights + ((size_t)r * (size_t)blocks_per_row * 210u);
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gb = gp + (size_t)b * 210u;
        __global const uchar* ub = up + (size_t)b * 210u;
        uint v_off               = b * 256u + n * 128u + pair * 32u + sub;
        float4 vlo               = vload4(0, vec + v_off);
        float4 vhi               = vload4(0, vec + v_off + 64u);

        {
            __global const char* sc = (__global const char*)(gb + 192u);
            float d                 = vload_half(104, (__global const half*)gb);
            float d_lo              = d * (float)sc[sc_base];
            float d_hi              = d * (float)sc[sc_base + 4u];
            uchar4 ql4              = vload4(0, gb + n * 64u + pair * 32u + sub);
            uchar4 qh4              = vload4(0, gb + 128u + n * 32u + sub);
            float4 wlo              = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
            float4 whi              = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
            acc_g                   = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), acc_g));
        }

        {
            __global const char* sc = (__global const char*)(ub + 192u);
            float d                 = vload_half(104, (__global const half*)ub);
            float d_lo              = d * (float)sc[sc_base];
            float d_hi              = d * (float)sc[sc_base + 4u];
            uchar4 ql4              = vload4(0, ub + n * 64u + pair * 32u + sub);
            uchar4 qh4              = vload4(0, ub + 128u + n * 32u + sub);
            float4 wlo              = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
            float4 whi              = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
            acc_u                   = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), acc_u));
        }
    }
    acc_g = herald_amd_gfx1200_wave32_sum(acc_g);
    acc_u = herald_amd_gfx1200_wave32_sum(acc_u);
    if (l == 0u) {
        dst[r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

// ============================================================================
// Section 3: Single-Token Embedding Lookup Kernels

/// @brief Wave32 tiny-batch (`batch <= 4`) `Q4_K` matrix multiply sharing weight reads (`REQ-009`, `OCL-002`).
/// @details Designed for MTP speculative verification (`batch = 2..4`): reads each 144-byte `Q4_K`
///          super-block once via the same coalesced 32-lane `uint` load as `herald_matvec_q4_k` and
///          accumulates up to 4 token outputs in registers. Launch as `global = rows * 32, local = 32`.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q4_K` weight tensor (`rows * (cols / 256) * 144` bytes).
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @param[in] batch Number of tokens (`1 <= batch <= 4`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_matmat_small_q4_k(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l              = (uint)get_local_id(0);
    uint chunk          = l >> 3;
    uint sub            = (l & 7u) * 4u;
    uint blocks_per_row = cols / 256u;
    // Scalar VGPR accumulators with ds_bpermute butterfly reduction eliminate LDS and scratch spilling.
    float a0                      = 0.0f;
    float a1                      = 0.0f;
    float a2                      = 0.0f;
    float a3                      = 0.0f;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)blocks_per_row * 144u);

    if (batch == 2u) {
        __global const float* m0 = mat;
        __global const float* m1 = mat + (size_t)cols;
        for (uint b = 0u; b < blocks_per_row; ++b) {
            __global const uchar* blk = row_ptr + (size_t)b * 144u;
            float d                   = vload_half(0, (__global const half*)blk);
            float dmin                = vload_half(1, (__global const half*)blk);
            uint sc0 = 0u, mn0_u = 0u, sc1 = 0u, mn1_u = 0u;
            herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &mn0_u, &sc1, &mn1_u);
            uint q4w   = ((__global const uint*)(blk + 16u))[l];
            float4 wlo = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
                (float)((q4w >> 24) & 0x0Fu));
            float4 whi = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu),
                (float)((q4w >> 20) & 0x0Fu), (float)((q4w >> 28) & 0x0Fu));
            float d0   = d * (float)sc0;
            float mn0  = -(dmin * (float)mn0_u);
            float d1   = d * (float)sc1;
            float mn1  = -(dmin * (float)mn1_u);
            uint v_off = b * 256u + chunk * 64u + sub;

            float4 v0lo = vload4(0, m0 + v_off);
            float4 v0hi = vload4(0, m0 + v_off + 32u);
            a0          = fma(d0, dot(wlo, v0lo), fma(mn0, v0lo.x + v0lo.y + v0lo.z + v0lo.w, a0));
            a0          = fma(d1, dot(whi, v0hi), fma(mn1, v0hi.x + v0hi.y + v0hi.z + v0hi.w, a0));

            float4 v1lo = vload4(0, m1 + v_off);
            float4 v1hi = vload4(0, m1 + v_off + 32u);
            a1          = fma(d0, dot(wlo, v1lo), fma(mn0, v1lo.x + v1lo.y + v1lo.z + v1lo.w, a1));
            a1          = fma(d1, dot(whi, v1hi), fma(mn1, v1hi.x + v1hi.y + v1hi.z + v1hi.w, a1));
        }
        a0 = herald_amd_gfx1200_wave32_sum(a0);
        a1 = herald_amd_gfx1200_wave32_sum(a1);
        if (l == 0u) {
            dst[r]                        = a0;
            dst[(size_t)rows + (size_t)r] = a1;
        }
        return;
    }

    __global const float* m0 = mat;
    __global const float* m1 = (batch > 1u) ? (mat + (size_t)cols) : mat;
    __global const float* m2 = (batch > 2u) ? (mat + (size_t)cols * 2u) : mat;
    __global const float* m3 = (batch > 3u) ? (mat + (size_t)cols * 3u) : mat;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 144u;
        float d                   = vload_half(0, (__global const half*)blk);
        float dmin                = vload_half(1, (__global const half*)blk);
        uint sc0 = 0u, mn0_u = 0u, sc1 = 0u, mn1_u = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &mn0_u, &sc1, &mn1_u);
        uint q4w   = ((__global const uint*)(blk + 16u))[l];
        float4 wlo = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
            (float)((q4w >> 24) & 0x0Fu));
        float4 whi = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu), (float)((q4w >> 20) & 0x0Fu),
            (float)((q4w >> 28) & 0x0Fu));
        float d0   = d * (float)sc0;
        float mn0  = -(dmin * (float)mn0_u);
        float d1   = d * (float)sc1;
        float mn1  = -(dmin * (float)mn1_u);
        uint v_off = b * 256u + chunk * 64u + sub;

        float4 v0lo = vload4(0, m0 + v_off);
        float4 v0hi = vload4(0, m0 + v_off + 32u);
        a0          = fma(d0, dot(wlo, v0lo), fma(mn0, v0lo.x + v0lo.y + v0lo.z + v0lo.w, a0));
        a0          = fma(d1, dot(whi, v0hi), fma(mn1, v0hi.x + v0hi.y + v0hi.z + v0hi.w, a0));
        if (batch > 1u) {
            float4 v1lo = vload4(0, m1 + v_off);
            float4 v1hi = vload4(0, m1 + v_off + 32u);
            a1          = fma(d0, dot(wlo, v1lo), fma(mn0, v1lo.x + v1lo.y + v1lo.z + v1lo.w, a1));
            a1          = fma(d1, dot(whi, v1hi), fma(mn1, v1hi.x + v1hi.y + v1hi.z + v1hi.w, a1));
        }
        if (batch > 2u) {
            float4 v2lo = vload4(0, m2 + v_off);
            float4 v2hi = vload4(0, m2 + v_off + 32u);
            a2          = fma(d0, dot(wlo, v2lo), fma(mn0, v2lo.x + v2lo.y + v2lo.z + v2lo.w, a2));
            a2          = fma(d1, dot(whi, v2hi), fma(mn1, v2hi.x + v2hi.y + v2hi.z + v2hi.w, a2));
        }
        if (batch > 3u) {
            float4 v3lo = vload4(0, m3 + v_off);
            float4 v3hi = vload4(0, m3 + v_off + 32u);
            a3          = fma(d0, dot(wlo, v3lo), fma(mn0, v3lo.x + v3lo.y + v3lo.z + v3lo.w, a3));
            a3          = fma(d1, dot(whi, v3hi), fma(mn1, v3hi.x + v3hi.y + v3hi.z + v3hi.w, a3));
        }
    }
    a0 = herald_amd_gfx1200_wave32_sum(a0);
    if (batch > 1u) {
        a1 = herald_amd_gfx1200_wave32_sum(a1);
    }
    if (batch > 2u) {
        a2 = herald_amd_gfx1200_wave32_sum(a2);
    }
    if (batch > 3u) {
        a3 = herald_amd_gfx1200_wave32_sum(a3);
    }
    if (l == 0u) {
        dst[r] = a0;
        if (batch > 1u) {
            dst[(size_t)rows + (size_t)r] = a1;
        }
        if (batch > 2u) {
            dst[(size_t)rows * 2u + (size_t)r] = a2;
        }
        if (batch > 3u) {
            dst[(size_t)rows * 3u + (size_t)r] = a3;
        }
    }
}

/// @brief Wave32 tiny-batch (`batch <= 4`) `Q5_K` matrix multiply sharing weight reads (`REQ-009`, `OCL-002`).
/// @details Launch as `global = rows * 32, local = 32`. Uses coalesced `uint` `qh`/`ql` loads,
///          `vload4` activations, factored `dmin * m * sum(v)`, and register-only `ds_bpermute` reduction.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q5_K` weight tensor (`rows * (cols / 256) * 176` bytes).
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @param[in] batch Number of tokens (`1 <= batch <= 4`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_matmat_small_q5_k(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l                        = (uint)get_local_id(0);
    uint chunk                    = l >> 3;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint sh0                      = chunk * 2u;
    uint sh1                      = sh0 + 1u;
    uint blocks_per_row           = cols / 256u;
    float a0                      = 0.0f;
    float a1                      = 0.0f;
    float a2                      = 0.0f;
    float a3                      = 0.0f;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)blocks_per_row * 176u);
    __global const float* m0      = mat;
    __global const float* m1      = (batch > 1u) ? (mat + (size_t)cols) : mat;
    __global const float* m2      = (batch > 2u) ? (mat + (size_t)cols * 2u) : mat;
    __global const float* m3      = (batch > 3u) ? (mat + (size_t)cols * 3u) : mat;

    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 176u;
        float d                   = vload_half(0, (__global const half*)blk);
        float dmin                = vload_half(1, (__global const half*)blk);
        uint sc0 = 0u, mn0_u = 0u, sc1 = 0u, mn1_u = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &mn0_u, &sc1, &mn1_u);
        uint qhw   = ((__global const uint*)(blk + 16u))[l8];
        uint qlw   = ((__global const uint*)(blk + 48u))[l];
        float4 wlo = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
            (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
            (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
            (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
        float4 whi = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
            (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
            (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
            (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
        float d0   = d * (float)sc0;
        float mn0  = -(dmin * (float)mn0_u);
        float d1   = d * (float)sc1;
        float mn1  = -(dmin * (float)mn1_u);
        uint v_off = b * 256u + chunk * 64u + sub;

        float4 v0lo = vload4(0, m0 + v_off);
        float4 v0hi = vload4(0, m0 + v_off + 32u);
        a0          = fma(d0, dot(wlo, v0lo), fma(mn0, v0lo.x + v0lo.y + v0lo.z + v0lo.w, a0));
        a0          = fma(d1, dot(whi, v0hi), fma(mn1, v0hi.x + v0hi.y + v0hi.z + v0hi.w, a0));
        if (batch > 1u) {
            float4 v1lo = vload4(0, m1 + v_off);
            float4 v1hi = vload4(0, m1 + v_off + 32u);
            a1          = fma(d0, dot(wlo, v1lo), fma(mn0, v1lo.x + v1lo.y + v1lo.z + v1lo.w, a1));
            a1          = fma(d1, dot(whi, v1hi), fma(mn1, v1hi.x + v1hi.y + v1hi.z + v1hi.w, a1));
        }
        if (batch > 2u) {
            float4 v2lo = vload4(0, m2 + v_off);
            float4 v2hi = vload4(0, m2 + v_off + 32u);
            a2          = fma(d0, dot(wlo, v2lo), fma(mn0, v2lo.x + v2lo.y + v2lo.z + v2lo.w, a2));
            a2          = fma(d1, dot(whi, v2hi), fma(mn1, v2hi.x + v2hi.y + v2hi.z + v2hi.w, a2));
        }
        if (batch > 3u) {
            float4 v3lo = vload4(0, m3 + v_off);
            float4 v3hi = vload4(0, m3 + v_off + 32u);
            a3          = fma(d0, dot(wlo, v3lo), fma(mn0, v3lo.x + v3lo.y + v3lo.z + v3lo.w, a3));
            a3          = fma(d1, dot(whi, v3hi), fma(mn1, v3hi.x + v3hi.y + v3hi.z + v3hi.w, a3));
        }
    }

    a0 = herald_amd_gfx1200_wave32_sum(a0);
    if (batch > 1u) {
        a1 = herald_amd_gfx1200_wave32_sum(a1);
    }
    if (batch > 2u) {
        a2 = herald_amd_gfx1200_wave32_sum(a2);
    }
    if (batch > 3u) {
        a3 = herald_amd_gfx1200_wave32_sum(a3);
    }
    if (l == 0u) {
        dst[r] = a0;
        if (batch > 1u) {
            dst[(size_t)rows + (size_t)r] = a1;
        }
        if (batch > 2u) {
            dst[(size_t)rows * 2u + (size_t)r] = a2;
        }
        if (batch > 3u) {
            dst[(size_t)rows * 3u + (size_t)r] = a3;
        }
    }
}

/// @brief Wave32 tiny-batch (`batch <= 4`) `Q6_K` matrix multiply sharing weight reads (`REQ-009`, `OCL-002`).
/// @details Covers `ffn_down`, `attn_v`, and tied `m_lmHead` during MTP speculative verification.
///          Uses 4-element-per-lane coalesced `vload4` on `uchar` `ql`/`qh`, `vload4` activations,
///          and register-only `ds_bpermute` Wave32 reduction. Launch as `global = rows * 32, local = 32`.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q6_K` weight tensor (`rows * (cols / 256) * 210` bytes).
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @param[in] batch Number of tokens (`1 <= batch <= 4`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_matmat_small_q6_k(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l                        = (uint)get_local_id(0);
    uint n                        = l >> 4;
    uint pair                     = (l >> 3) & 1u;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint is                       = l8 >> 2;
    uint sh_lo                    = pair * 2u;
    uint sh_hi                    = sh_lo + 4u;
    uint sc_base                  = n * 8u + is + pair * 2u;
    uint blocks_per_row           = cols / 256u;
    float a0                      = 0.0f;
    float a1                      = 0.0f;
    float a2                      = 0.0f;
    float a3                      = 0.0f;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)blocks_per_row * 210u);
    __global const float* m0      = mat;
    __global const float* m1      = (batch > 1u) ? (mat + (size_t)cols) : mat;
    __global const float* m2      = (batch > 2u) ? (mat + (size_t)cols * 2u) : mat;
    __global const float* m3      = (batch > 3u) ? (mat + (size_t)cols * 3u) : mat;

    if (batch == 2u) {
        for (uint b = 0u; b < blocks_per_row; ++b) {
            __global const uchar* blk = row_ptr + (size_t)b * 210u;
            __global const char* sc   = (__global const char*)(blk + 192u);
            float d                   = vload_half(104, (__global const half*)blk);
            float d_lo                = d * (float)sc[sc_base];
            float d_hi                = d * (float)sc[sc_base + 4u];
            uchar4 ql4                = vload4(0, blk + n * 64u + pair * 32u + sub);
            uchar4 qh4                = vload4(0, blk + 128u + n * 32u + sub);
            float4 wlo                = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
            float4 whi                = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
            uint v_off                = b * 256u + n * 128u + pair * 32u + sub;
            float4 v0lo               = vload4(0, m0 + v_off);
            float4 v0hi               = vload4(0, m0 + v_off + 64u);
            float4 v1lo               = vload4(0, m1 + v_off);
            float4 v1hi               = vload4(0, m1 + v_off + 64u);
            a0                        = fma(d_lo, dot(wlo, v0lo), fma(d_hi, dot(whi, v0hi), a0));
            a1                        = fma(d_lo, dot(wlo, v1lo), fma(d_hi, dot(whi, v1hi), a1));
        }
        a0 = herald_amd_gfx1200_wave32_sum(a0);
        a1 = herald_amd_gfx1200_wave32_sum(a1);
        if (l == 0u) {
            dst[r]                        = a0;
            dst[(size_t)rows + (size_t)r] = a1;
        }
        return;
    }

    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 210u;
        __global const char* sc   = (__global const char*)(blk + 192u);
        float d                   = vload_half(104, (__global const half*)blk);
        float d_lo                = d * (float)sc[sc_base];
        float d_hi                = d * (float)sc[sc_base + 4u];
        uchar4 ql4                = vload4(0, blk + n * 64u + pair * 32u + sub);
        uchar4 qh4                = vload4(0, blk + 128u + n * 32u + sub);
        float4 wlo                = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
        float4 whi                = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
        uint v_off                = b * 256u + n * 128u + pair * 32u + sub;
        float4 v0lo               = vload4(0, m0 + v_off);
        float4 v0hi               = vload4(0, m0 + v_off + 64u);
        a0                        = fma(d_lo, dot(wlo, v0lo), fma(d_hi, dot(whi, v0hi), a0));
        if (batch > 1u) {
            float4 v1lo = vload4(0, m1 + v_off);
            float4 v1hi = vload4(0, m1 + v_off + 64u);
            a1          = fma(d_lo, dot(wlo, v1lo), fma(d_hi, dot(whi, v1hi), a1));
        }
        if (batch > 2u) {
            float4 v2lo = vload4(0, m2 + v_off);
            float4 v2hi = vload4(0, m2 + v_off + 64u);
            a2          = fma(d_lo, dot(wlo, v2lo), fma(d_hi, dot(whi, v2hi), a2));
        }
        if (batch > 3u) {
            float4 v3lo = vload4(0, m3 + v_off);
            float4 v3hi = vload4(0, m3 + v_off + 64u);
            a3          = fma(d_lo, dot(wlo, v3lo), fma(d_hi, dot(whi, v3hi), a3));
        }
    }

    a0 = herald_amd_gfx1200_wave32_sum(a0);
    if (batch > 1u) {
        a1 = herald_amd_gfx1200_wave32_sum(a1);
    }
    if (batch > 2u) {
        a2 = herald_amd_gfx1200_wave32_sum(a2);
    }
    if (batch > 3u) {
        a3 = herald_amd_gfx1200_wave32_sum(a3);
    }
    if (l == 0u) {
        dst[r] = a0;
        if (batch > 1u) {
            dst[(size_t)rows + (size_t)r] = a1;
        }
        if (batch > 2u) {
            dst[(size_t)rows * 2u + (size_t)r] = a2;
        }
        if (batch > 3u) {
            dst[(size_t)rows * 3u + (size_t)r] = a3;
        }
    }
}

/// @brief Wave32 register-tiled small-batch `Q8_0` matrix multiplication (`B <= 15`, `REQ-008`, `REQ-019`, `OCL-005`).
/// @details Processes 4 `Q8_0` blocks per Wave32 iteration (`34` B / `32` elems, 2-byte aligned `vload_half`
///          + `vload4` on `char` weights with no 4-byte integer casts) and tiles up to 8 output tokens
///          per pass using scalar accumulators (`a0..a7`, zero LDS, zero barriers, zero scratch spills).
///          Reads the entire weight matrix once for `batch <= 8`.
///          Launch as `global = rows * 32, local = 32` with `(cols % 32) == 0`.
/// @param[out] dst Output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q8_0` weight tensor (`rows * (cols / 32) * 34` bytes).
/// @param[in] mat Input activation matrix `[batch, cols]` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (multiple of `32`).
/// @param[in] batch Number of input tokens (`>= 1`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_matmat_small_q8_0(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l                        = (uint)get_local_id(0);
    uint blk_lane                 = l >> 3;
    uint sub                      = (l & 7u) * 4u;
    uint blocks_per_row           = cols / 32u;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)blocks_per_row * 34u);

    for (uint t0 = 0u; t0 < batch; t0 += 8u) {
        uint cnt                 = min(8u, batch - t0);
        __global const float* x0 = mat + (size_t)(t0 + 0u) * (size_t)cols;
        __global const float* x1 = (cnt >= 2u) ? (mat + (size_t)(t0 + 1u) * (size_t)cols) : x0;
        __global const float* x2 = (cnt >= 3u) ? (mat + (size_t)(t0 + 2u) * (size_t)cols) : x0;
        __global const float* x3 = (cnt >= 4u) ? (mat + (size_t)(t0 + 3u) * (size_t)cols) : x0;
        __global const float* x4 = (cnt >= 5u) ? (mat + (size_t)(t0 + 4u) * (size_t)cols) : x0;
        __global const float* x5 = (cnt >= 6u) ? (mat + (size_t)(t0 + 5u) * (size_t)cols) : x0;
        __global const float* x6 = (cnt >= 7u) ? (mat + (size_t)(t0 + 6u) * (size_t)cols) : x0;
        __global const float* x7 = (cnt == 8u) ? (mat + (size_t)(t0 + 7u) * (size_t)cols) : x0;

        float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        float a4 = 0.0f, a5 = 0.0f, a6 = 0.0f, a7 = 0.0f;

        for (uint b = blk_lane; b < blocks_per_row; b += 4u) {
            __global const uchar* blk = row_ptr + (size_t)b * 34u;
            float d                   = vload_half(0, (__global const half*)blk);
            char4 q4                  = vload4(0, (__global const char*)(blk + 2u) + sub);
            float4 w4                 = (float4)((float)q4.x, (float)q4.y, (float)q4.z, (float)q4.w) * d;
            uint v_off                = b * 32u + sub;

            a0 += dot(w4, vload4(0, x0 + v_off));
            if (cnt >= 2u) {
                a1 += dot(w4, vload4(0, x1 + v_off));
            }
            if (cnt >= 3u) {
                a2 += dot(w4, vload4(0, x2 + v_off));
            }
            if (cnt >= 4u) {
                a3 += dot(w4, vload4(0, x3 + v_off));
            }
            if (cnt >= 5u) {
                a4 += dot(w4, vload4(0, x4 + v_off));
            }
            if (cnt >= 6u) {
                a5 += dot(w4, vload4(0, x5 + v_off));
            }
            if (cnt >= 7u) {
                a6 += dot(w4, vload4(0, x6 + v_off));
            }
            if (cnt == 8u) {
                a7 += dot(w4, vload4(0, x7 + v_off));
            }
        }

        a0 = herald_amd_gfx1200_wave32_sum(a0);
        if (l == 0u) {
            dst[(size_t)(t0 + 0u) * (size_t)rows + (size_t)r] = a0;
        }
        if (cnt >= 2u) {
            a1 = herald_amd_gfx1200_wave32_sum(a1);
            if (l == 0u) {
                dst[(size_t)(t0 + 1u) * (size_t)rows + (size_t)r] = a1;
            }
        }
        if (cnt >= 3u) {
            a2 = herald_amd_gfx1200_wave32_sum(a2);
            if (l == 0u) {
                dst[(size_t)(t0 + 2u) * (size_t)rows + (size_t)r] = a2;
            }
        }
        if (cnt >= 4u) {
            a3 = herald_amd_gfx1200_wave32_sum(a3);
            if (l == 0u) {
                dst[(size_t)(t0 + 3u) * (size_t)rows + (size_t)r] = a3;
            }
        }
        if (cnt >= 5u) {
            a4 = herald_amd_gfx1200_wave32_sum(a4);
            if (l == 0u) {
                dst[(size_t)(t0 + 4u) * (size_t)rows + (size_t)r] = a4;
            }
        }
        if (cnt >= 6u) {
            a5 = herald_amd_gfx1200_wave32_sum(a5);
            if (l == 0u) {
                dst[(size_t)(t0 + 5u) * (size_t)rows + (size_t)r] = a5;
            }
        }
        if (cnt >= 7u) {
            a6 = herald_amd_gfx1200_wave32_sum(a6);
            if (l == 0u) {
                dst[(size_t)(t0 + 6u) * (size_t)rows + (size_t)r] = a6;
            }
        }
        if (cnt == 8u) {
            a7 = herald_amd_gfx1200_wave32_sum(a7);
            if (l == 0u) {
                dst[(size_t)(t0 + 7u) * (size_t)rows + (size_t)r] = a7;
            }
        }
    }
}

/// @brief Sum sparse attention scores in every lane of a complete Wave32.
/// @details Data parallel primitives preserve each butterfly operand (`AMD RDNA4 ISA`, `OCL-005-14`).
/// @param[in] v Partial score for this lane.
/// @return The same ordered sum as the five cross-lane exchanges.
/// @satisfies OCL-005-14
static inline float herald_amd_gfx1200_sparse_sum(float v)
{
    const uint lane = (uint)get_local_id(0) & 31u;
    v += as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 16u) << 2), as_int(v)));
    // Rotate each 16-lane row by eight. Reverse eight lanes then four to exchange adjacent quads.
    v += as_float(__builtin_amdgcn_mov_dpp(as_int(v), 0x128, 15, 15, true));
    const int mirrored = __builtin_amdgcn_mov_dpp(as_int(v), 0x141, 15, 15, true);
    v += as_float(__builtin_amdgcn_mov_dpp(mirrored, 0x1b, 15, 15, true));
    // The quad permutations select lanes [2,3,0,1] and [1,0,3,2].
    v += as_float(__builtin_amdgcn_mov_dpp(as_int(v), 0x4e, 15, 15, true));
    v += as_float(__builtin_amdgcn_mov_dpp(as_int(v), 0xb1, 15, 15, true));
    return v;
}

/// @brief Accumulate one ordered range of dense or selected positions.
/// @details Read cache and index buffers from global memory under `OCL-005-10`.
///          Inline the format and dense index choice before the Wave32 loop.
///          Empty splits retain the zero denominator sentinel for stage two.
/// @param[out] partial_out Per-split weighted values.
/// @param[out] partial_max Per-split maximum scores.
/// @param[out] partial_denom Per-split sums of weights.
/// @param[in] q Query heads with 256 components each.
/// @param[in] k_cache Token-major key storage.
/// @param[in] v_cache Token-major value storage.
/// @param[in] selected_indices Ordered sparse positions or a null pointer for dense attention.
/// @param[in] num_q_heads Query head count.
/// @param[in] num_kv_heads Key and value head count.
/// @param[in] seq_len Number of positions in the active sequence or selection.
/// @param[in] split_k Partition count.
/// @param[in] scale Score multiplier.
/// @param[in] kv_type Cache storage format.
/// @param[in] sparse Select indexed positions and the full-wave sparse reduction at compile time.
/// @satisfies OCL-005-10
static inline void herald_amd_gfx1200_gqa_range(__global float* partial_out, __global float* partial_max,
    __global float* partial_denom, __global const float* q, __global const uchar* k_cache,
    __global const uchar* v_cache, __global const uint* selected_indices, uint num_q_heads, uint num_kv_heads,
    uint seq_len, uint split_k, float scale, uint kv_type, bool sparse)
{
    uint lid          = (uint)get_local_id(0);
    uint lane         = lid & 31u;
    uint wave         = lid >> 5;
    uint waves_per_wg = (uint)get_local_size(0) >> 5;
    uint qh           = (uint)get_group_id(0) * waves_per_wg + wave;
    if (qh >= num_q_heads) {
        return;
    }
    uint s          = (uint)get_group_id(1);
    uint group_size = num_q_heads / num_kv_heads;
    uint kvh        = qh / group_size;
    uint chunk      = (seq_len + split_k - 1u) / split_k;
    uint t_start    = s * chunk;
    uint t_end      = min(seq_len, t_start + chunk);
    size_t meta_idx = (size_t)qh * (size_t)split_k + (size_t)s;

    if (t_start >= t_end) {
        // Mark empty tail splits with denom = 0 so stage 2 skips them without producing NaN.
        __global float4* p4             = (__global float4*)partial_out;
        p4[meta_idx * 64u + lane]       = (float4)(0.0f);
        p4[meta_idx * 64u + 32u + lane] = (float4)(0.0f);
        if (lane == 0u) {
            partial_max[meta_idx]   = -FLT_MAX;
            partial_denom[meta_idx] = 0.0f;
        }
        return;
    }

    __global const float4* q4 = (__global const float4*)q;
    size_t q4_base            = (size_t)qh * 64u;
    size_t row_bytes          = herald_kv_bytes(kv_type, (size_t)num_kv_heads * 256u);
    size_t head_bytes         = herald_kv_bytes(kv_type, 256u);
    size_t kvh_byte_off       = (size_t)kvh * head_bytes;

    float4 q_lo         = q4[q4_base + lane];
    float4 q_hi         = q4[q4_base + 32u + lane];
    float4 acc_lo       = (float4)(0.0f);
    float4 acc_hi       = (float4)(0.0f);
    float running_max   = -FLT_MAX;
    float running_denom = 0.0f;

    for (uint t = t_start; t < t_end; ++t) {
        uint position   = sparse ? selected_indices[t] : t;
        size_t head_off = (size_t)position * row_bytes + kvh_byte_off;
        float4 k_lo     = herald_kv_load4_256(k_cache, head_off, lane, kv_type);
        float4 k_hi     = herald_kv_load4_256(k_cache, head_off, lane + 32u, kv_type);
        float part      = dot(q_lo, k_lo) + dot(q_hi, k_hi);
        float score     = (sparse ? herald_amd_gfx1200_sparse_sum(part) : herald_amd_gfx1200_wave32_sum(part)) * scale;
        float new_max   = (t == t_start) ? score : fmax(running_max, score);
        float rescale   = (t == t_start) ? 0.0f : exp(running_max - new_max);
        float w         = exp(score - new_max);
        running_denom   = fma(running_denom, rescale, w);
        running_max     = new_max;
        float4 v_lo     = herald_kv_load4_256(v_cache, head_off, lane, kv_type);
        float4 v_hi     = herald_kv_load4_256(v_cache, head_off, lane + 32u, kv_type);
        acc_lo          = fma(acc_lo, (float4)(rescale), (float4)(w)*v_lo);
        acc_hi          = fma(acc_hi, (float4)(rescale), (float4)(w)*v_hi);
    }

    __global float4* p4             = (__global float4*)partial_out;
    p4[meta_idx * 64u + lane]       = acc_lo;
    p4[meta_idx * 64u + 32u + lane] = acc_hi;
    if (lane == 0u) {
        partial_max[meta_idx]   = running_max;
        partial_denom[meta_idx] = running_denom;
    }
}

/// @brief Stage 1 of Split-K FlashDecoding GQA attention for `head_dim == 256` (`REQ-009`, `OCL-002`).
/// @brief Stage 1 of Wave32 `ds_bpermute` GQA-grouped Split-K FlashDecoding (`REQ-009`, `REQ-019`, `OCL-005`).
/// @details Partitions `[0, seq_len)` across `split_k` workgroups per query head using zero LDS and
///          zero barriers per KV token via `__builtin_amdgcn_ds_bpermute`. Each Wave32 holds all 256
///          elements of one query head (`8` floats/lane). Grouping `waves_per_wg` query heads that
///          share the same KV head inside one workgroup lets them share L1 KV cache reads automatically.
///          Launch as `global = (num_q_heads * 32, split_k), local = (waves_per_wg * 32, 1)`.
/// @param[out] partial_out Unnormalized numerator buffer `[num_q_heads, split_k, 256]`.
/// @param[out] partial_max Per-split running max buffer `[num_q_heads, split_k]`.
/// @param[out] partial_denom Per-split running denominator buffer `[num_q_heads, split_k]`.
/// @param[in] q Query tensor of shape `[num_q_heads, 256]` floats.
/// @param[in] k_cache Byte-addressed token-major key cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] v_cache Byte-addressed token-major value cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] seq_len Total cached sequence length (`>= 1`).
/// @param[in] split_k Number of sequence-axis partitions per head.
/// @param[in] scale Attention scaling factor (`1 / sqrt(256)`).
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_gqa_splitk_stage1(__global float* partial_out, __global float* partial_max,
    __global float* partial_denom, __global const float* q, __global const uchar* k_cache,
    __global const uchar* v_cache, uint num_q_heads, uint num_kv_heads, uint seq_len, uint split_k, float scale,
    uint kv_type)
{
    // OCL-005-02 keeps position order. A uniform Q4_0 branch removes format tests from each cache read.
    if (kv_type == 3u) {
        herald_amd_gfx1200_gqa_range(partial_out, partial_max, partial_denom, q, k_cache, v_cache,
            (__global const uint*)0, num_q_heads, num_kv_heads, seq_len, split_k, scale, 3u, false);
    } else {
        herald_amd_gfx1200_gqa_range(partial_out, partial_max, partial_denom, q, k_cache, v_cache,
            (__global const uint*)0, num_q_heads, num_kv_heads, seq_len, split_k, scale, kv_type, false);
    }
}

/// @brief Stage 2 of Wave32 Split-K FlashDecoding combining per-split log-sum-exp accumulators (`REQ-009`, `OCL-005`).
/// @details Launch as `global = num_q_heads * 32, local = 32` for `head_dim == 256`.
///          Finds the global max across non-empty splits (`partial_denom > 0.0f`), rescales each split's
///          numerator and denominator by `exp(split_max - global_max)`, and normalises the final output.
/// @param[out] out Final attention output tensor `[num_q_heads, 256]`.
/// @param[in] partial_out Unnormalized numerator buffer from stage 1 `[num_q_heads, split_k, 256]`.
/// @param[in] partial_max Per-split running max buffer `[num_q_heads, split_k]`.
/// @param[in] partial_denom Per-split running denominator buffer `[num_q_heads, split_k]`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] split_k Number of sequence-axis partitions per head.
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_gqa_splitk_combine(__global float* out, __global const float* partial_out,
    __global const float* partial_max, __global const float* partial_denom, uint num_q_heads, uint split_k)
{
    uint qh = (uint)get_group_id(0);
    if (qh >= num_q_heads) {
        return;
    }
    uint lane        = (uint)get_local_id(0) & 31u;
    size_t meta_base = (size_t)qh * (size_t)split_k;

    float global_max = -FLT_MAX;
    for (uint s = 0u; s < split_k; ++s) {
        if (partial_denom[meta_base + s] > 0.0f) {
            global_max = fmax(global_max, partial_max[meta_base + s]);
        }
    }

    __global const float4* p4 = (__global const float4*)partial_out;
    float4 num_lo             = (float4)(0.0f);
    float4 num_hi             = (float4)(0.0f);
    float den                 = 0.0f;
    for (uint s = 0u; s < split_k; ++s) {
        float ds = partial_denom[meta_base + s];
        // Skip empty splits so exp(-FLT_MAX - global_max) cannot underflow or propagate NaN.
        if (ds > 0.0f) {
            float sc = exp(partial_max[meta_base + s] - global_max);
            num_lo   = fma(p4[(meta_base + s) * 64u + lane], (float4)(sc), num_lo);
            num_hi   = fma(p4[(meta_base + s) * 64u + 32u + lane], (float4)(sc), num_hi);
            den      = fma(ds, sc, den);
        }
    }
    float inv_den                       = 1.0f / den;
    __global float4* out4               = (__global float4*)out;
    out4[(size_t)qh * 64u + lane]       = num_lo * inv_den;
    out4[(size_t)qh * 64u + 32u + lane] = num_hi * inv_den;
}

// ============================================================================
// Section 6: RDNA 4 Register-Resident Batched Gated DeltaNet Prefill

/// @brief Register-resident batched Gated DeltaNet step for `head_dim == 128` on AMD `gfx1200` (`REQ-008`, `REQ-009`,
/// `OCL-005`).
/// @details Keeps each head's `128x128` recurrent state matrix partitioned across 256 lanes (`float s[64]`
///          per lane) across the entire `t = 0..batch-1` loop, loading and storing global `state` once
///          per kernel launch instead of `2 * batch` times. Launch as
///          `global = num_heads * 256, local = 256` with `head_dim == 128`.
/// @param[out] out Output tensor `[batch, num_heads, 128]` floats.
/// @param[in,out] state Recurrent state tensor `[num_heads, 128, 128]` floats.
/// @param[in] q Query tensor `[batch, num_heads, 128]` floats.
/// @param[in] k Key tensor `[batch, num_heads, 128]` floats.
/// @param[in] v Value tensor `[batch, num_heads, 128]` floats.
/// @param[in] decay Decay scalars `[batch, num_heads]` floats.
/// @param[in] beta Beta scalars `[batch, num_heads]` floats.
/// @param[in] num_heads Number of value/state heads.
/// @param[in] head_dim Square state matrix dimension per head (must be `128`).
/// @param[in] batch Number of tokens to process sequentially.
/// @satisfies OCL-005-02
__kernel void herald_amd_gfx1200_gated_deltanet_batch(__global float* out, __global float* state,
    __global const float* q, __global const float* k, __global const float* v, __global const float* decay,
    __global const float* beta, uint num_heads, uint head_dim, uint batch)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads || head_dim != 128u) {
        return;
    }
    uint lid       = (uint)get_local_id(0);
    uint j         = lid & 127u;
    uint half_r    = lid >> 7;
    uint r_base    = half_r * 64u;
    uint vec_total = num_heads * 128u;
    size_t s_base  = (size_t)h * (size_t)(128u * 128u);

    __local float k_loc[128];
    __local float q_loc[128];
    __local float half_pred[128];
    __local float half_acc[128];

    // Load the entire 128x128 state tile into per-lane registers once for the whole prefill chunk.
    float s[64];
#pragma unroll
    for (uint i = 0u; i < 64u; ++i) {
        s[i] = state[s_base + (size_t)(r_base + i) * 128u + (size_t)j];
    }

    for (uint t = 0u; t < batch; ++t) {
        size_t vec_base = (size_t)t * (size_t)vec_total + (size_t)(h * 128u);
        size_t h_idx    = (size_t)t * (size_t)num_heads + (size_t)h;
        float g         = decay[h_idx];
        float b         = beta[h_idx];
        if (half_r == 0u) {
            k_loc[j] = k[vec_base + j];
        } else {
            q_loc[j] = q[vec_base + j];
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float pred_part = 0.0f;
#pragma unroll
        for (uint i = 0u; i < 64u; ++i) {
            pred_part = fma(s[i] * g, k_loc[r_base + i], pred_part);
        }
        if (half_r == 1u) {
            half_pred[j] = pred_part;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        if (half_r == 0u) {
            half_pred[j] = b * (v[vec_base + j] - (pred_part + half_pred[j]));
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float b_err    = half_pred[j];
        float acc_part = 0.0f;
#pragma unroll
        for (uint i = 0u; i < 64u; ++i) {
            s[i]     = fma(s[i], g, b_err * k_loc[r_base + i]);
            acc_part = fma(s[i], q_loc[r_base + i], acc_part);
        }
        if (half_r == 1u) {
            half_acc[j] = acc_part;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        if (half_r == 0u) {
            out[vec_base + j] = acc_part + half_acc[j];
        }
    }

    // Flush the updated state back to global memory once at the end of the chunk.
#pragma unroll
    for (uint i = 0u; i < 64u; ++i) {
        state[s_base + (size_t)(r_base + i) * 128u + (size_t)j] = s[i];
    }
}

// ============================================================================
// Section 7: Native RDNA 4 (gfx1200) 16x16x16 WMMA Batched Prefill GEMM Kernels
#pragma OPENCL EXTENSION cl_khr_fp16 : enable

/// @brief Stores a `16x16` Wave32 WMMA output fragment to row-major `[batch, rows]` (`REQ-008`, `OCL-005`).
/// @details Per empirically verified `AMD RDNA4 ISA` (`gfx1200`) Wave32 fragment mapping,
///          lane `(hgrp * 16 + lane16)` holds `c.s[i] = C[m = hgrp * 8 + i, n = lane16]`.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] acc Eight FP32 accumulator lanes for the calling thread.
/// @param[in] t_base Base token index (`m` row) for `acc.s0`.
/// @param[in] r Weight row index (`n` column) for this lane.
/// @param[in] rows Number of output columns (weight rows).
/// @param[in] batch Number of tokens in the batch.
/// @satisfies OCL-005-03
static inline void herald_amd_gfx1200_store_wmma_tile(
    __global float* dst, float8 acc, uint t_base, uint r, uint rows, uint batch)
{
    if (r >= rows) {
        return;
    }
    if (t_base + 0u < batch) {
        dst[(size_t)(t_base + 0u) * (size_t)rows + (size_t)r] = acc.s0;
    }
    if (t_base + 1u < batch) {
        dst[(size_t)(t_base + 1u) * (size_t)rows + (size_t)r] = acc.s1;
    }
    if (t_base + 2u < batch) {
        dst[(size_t)(t_base + 2u) * (size_t)rows + (size_t)r] = acc.s2;
    }
    if (t_base + 3u < batch) {
        dst[(size_t)(t_base + 3u) * (size_t)rows + (size_t)r] = acc.s3;
    }
    if (t_base + 4u < batch) {
        dst[(size_t)(t_base + 4u) * (size_t)rows + (size_t)r] = acc.s4;
    }
    if (t_base + 5u < batch) {
        dst[(size_t)(t_base + 5u) * (size_t)rows + (size_t)r] = acc.s5;
    }
    if (t_base + 6u < batch) {
        dst[(size_t)(t_base + 6u) * (size_t)rows + (size_t)r] = acc.s6;
    }
    if (t_base + 7u < batch) {
        dst[(size_t)(t_base + 7u) * (size_t)rows + (size_t)r] = acc.s7;
    }
}

/// @brief Coalesced Wave32 RDNA 4 fused Hyper-Connection up-projection and stream combine (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details Launches one Wave32 (`local = (32, 1)`) per `(d, t)` output element so adjacent lanes read
///          contiguous `half` weights along `lo_dim` (coalesced 64 B cache-line fetches) and reduce with
///          register-only `ds_bpermute` (`herald_amd_gfx1200_wave32_sum`) with zero LDS and zero barriers.
///          Matches `herald_hc_combine_streams` mean normalisation (`/ hc_count`).
/// @brief 4-wave RDNA 4 fused `F16` `hc_*_up` + `hcCombineStreams` (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(hidden_dim/4)*128, batch), local = (128, 1)`. Stages `lo_act`
///          in LDS when `lo_dim <= 512`, optionally fusing `hcActivateLo` in-place, and streams `up_weights_f16` via
///          `vload_half4`.
/// @param[out] dst Output combined hidden matrix `[batch, hidden_dim]` floats.
/// @param[in] res_hc Normed residual streams `[batch, hc_count, hidden_dim]` floats.
/// @param[in] up_weights_f16 Row-major FP16 up-projection weights `[hc_count * hidden_dim, lo_dim]`.
/// @param[in,out] lo_act Low-rank input `[batch, lo_stride]` floats; trailing `hc_count` logits scaled when
/// `activate_in_place != 0`.
/// @param[in] hc_count Number of Hyper-Connection streams.
/// @param[in] hidden_dim Per-stream hidden width.
/// @param[in] lo_dim Active low-rank width.
/// @param[in] lo_stride Row stride of `lo_act` (`>= lo_dim`).
/// @param[in] batch Token count.
/// @param[in] activate_in_place Non-zero to fuse `hcActivateLo` in-place while staging `lo_act`.
/// @satisfies OCL-005-03
__kernel void herald_amd_gfx1200_hc_up_combine(__global float* dst, __global const float* res_hc,
    __global const half* up_weights_f16, __global float* lo_act, uint hc_count, uint hidden_dim, uint lo_dim,
    uint lo_stride, uint batch, uint activate_in_place)
{
    __local float lo_lds[512];
    uint lid           = (uint)get_local_id(0);
    uint wid           = lid >> 5;
    uint lane          = lid & 31u;
    uint d             = (uint)get_group_id(0) * 4u + wid;
    uint t             = (uint)get_group_id(1);
    bool use_lds       = (t < batch) && (lo_dim <= 512u);
    float inv_hc       = 1.0f / (float)hc_count;
    __global float* lo = lo_act + (size_t)t * (size_t)lo_stride;
    if ((activate_in_place != 0u) && (t < batch) && ((uint)get_group_id(0) == 0u) && (lid < hc_count)) {
        lo[lo_dim + lid] *= inv_hc;
    }
    if (use_lds) {
        for (uint j = lid; j < lo_dim; j += 128u) {
            float lv = lo[j];
            if (activate_in_place != 0u) {
                lv *= inv_hc;
                lv = lv / (1.0f + exp(-lv));
            }
            lo_lds[j] = lv;
        }
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    if (d >= hidden_dim || t >= batch) {
        return;
    }
    __global const float* rh = res_hc + (size_t)t * (size_t)hc_count * (size_t)hidden_dim;
    uint tail_base           = (lo_dim / 4u) * 4u;
    float sum                = 0.0f;
    for (uint s = 0u; s < hc_count; ++s) {
        __global const half* wrow = up_weights_f16 + ((size_t)s * (size_t)hidden_dim + (size_t)d) * (size_t)lo_dim;
        float acc                 = 0.0f;
        if (use_lds) {
            for (uint j = lane * 4u; j + 4u <= lo_dim; j += 128u) {
                acc += dot(vload_half4(0, wrow + j), vload4(0, &lo_lds[j]));
            }
            for (uint j = tail_base + lane; j < lo_dim; j += 32u) {
                acc = fma(vload_half(0, wrow + j), lo_lds[j], acc);
            }
        } else {
            for (uint j = lane * 4u; j + 4u <= lo_dim; j += 128u) {
                float4 lv4 = vload4(0, lo + j);
                if (activate_in_place != 0u) {
                    lv4 *= inv_hc;
                    lv4 = lv4 / (1.0f + exp(-lv4));
                }
                acc += dot(vload_half4(0, wrow + j), lv4);
            }
            for (uint j = tail_base + lane; j < lo_dim; j += 32u) {
                float lv = lo[j];
                if (activate_in_place != 0u) {
                    lv *= inv_hc;
                    lv = lv / (1.0f + exp(-lv));
                }
                acc = fma(vload_half(0, wrow + j), lv, acc);
            }
        }
        float gate = herald_amd_gfx1200_wave32_sum(acc);
        if (lane == 0u) {
            float sig = 1.0f / (1.0f + exp(-gate));
            sum       = fma(sig, rh[(size_t)s * (size_t)hidden_dim + (size_t)d], sum);
        }
    }
    if (lane == 0u) {
        dst[(size_t)t * (size_t)hidden_dim + (size_t)d] = sum * inv_hc;
    }
}

/// @brief Wave32 RDNA 4 fused `hcActivateLo` + `Q8_0` `hc_*_up` + `hcCombineStreams` (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Zero LDS, zero barriers (`global = (hidden_dim * 32, batch), local = (32, 1)`). Specialises
///          `lo_dim == 256 && hc_count == 4` with 8-lane-per-block coalesced `Q8_0` `ushort2` loads,
///          VGPR-cached activated `lo`, and overlapped 4-stream accumulation before lane-zero reduction and `exp()`.
/// @param[out] dst Output combined hidden matrix `[batch, hidden_dim]` floats.
/// @param[in] res_hc Normed residual streams `[batch, hc_count, hidden_dim]` floats.
/// @param[in] up_weights_q8_0 Row-major `Q8_0` up-projection weights `[hc_count * hidden_dim, lo_dim]`.
/// @param[in,out] lo_inject Raw `[batch, lo_dim + hc_count]` buffer; trailing `hc_count` inject logits scaled in-place.
/// @param[in] hc_count Number of Hyper-Connection streams.
/// @param[in] hidden_dim Per-stream hidden dimension.
/// @param[in] lo_dim Active low-rank width (multiple of `32`).
/// @param[in] batch Token count.
/// @satisfies OCL-005-03
/// @satisfies OCL-005-11
/// @satisfies OCL-005-18
__kernel void herald_amd_gfx1200_hc_up_combine_q8_0(__global float* dst, __global const float* res_hc,
    __global const uchar* up_weights_q8_0, __global float* lo_inject, uint hc_count, uint hidden_dim, uint lo_dim,
    uint batch)
{
    uint d    = (uint)get_group_id(0);
    uint t    = (uint)get_group_id(1);
    uint lane = (uint)get_local_id(0);
    if (d >= hidden_dim || t >= batch) {
        return;
    }
    uint stride    = lo_dim + hc_count;
    size_t lo_base = (size_t)t * (size_t)stride;
    float inv_hc   = 1.0f / (float)hc_count;
    if (get_group_id(0) == 0u && lane < hc_count) {
        lo_inject[lo_base + (size_t)lo_dim + (size_t)lane] *= inv_hc;
    }
    __global const float* lo_raw = lo_inject + lo_base;
    __global const float* rh     = res_hc + (size_t)t * (size_t)hc_count * (size_t)hidden_dim;
    float sum                    = 0.0f;

    if (lo_dim == 256u && hc_count == 4u) {
        uint blk_lane = lane >> 3;
        uint sub      = (lane & 7u) * 4u;
        uint v_off_lo = blk_lane * 32u + sub;
        uint v_off_hi = (blk_lane + 4u) * 32u + sub;
        float4 v_lo   = vload4(0, lo_raw + v_off_lo) * inv_hc;
        float4 v_hi   = vload4(0, lo_raw + v_off_hi) * inv_hc;
        v_lo          = v_lo / (1.0f + exp(-v_lo));
        v_hi          = v_hi / (1.0f + exp(-v_hi));

        size_t row_bytes            = 8u * 34u;
        size_t stream_bytes         = (size_t)hidden_dim * row_bytes;
        __global const uchar* base0 = up_weights_q8_0 + (size_t)d * row_bytes + (size_t)blk_lane * 34u;
        // OCL-005-18. Each quartet stays inside one eight-lane block. Lane j supplies
        // both half scales for stream j. Broadcast before the lane-zero reduction.
        __global const uchar* owner = base0 + (size_t)(lane & 3u) * stream_bytes;
        ushort2 pair_bits = (ushort2)(*(__global const ushort*)owner, *(__global const ushort*)(owner + 4u * 34u));
        int bits          = as_int(pair_bits);
        int scales[4]     = { __builtin_amdgcn_mov_dpp(bits, 0x00, 15, 15, true),
            __builtin_amdgcn_mov_dpp(bits, 0x55, 15, 15, true), __builtin_amdgcn_mov_dpp(bits, 0xaa, 15, 15, true),
            __builtin_amdgcn_mov_dpp(bits, 0xff, 15, 15, true) };
        float gates[4];
#pragma unroll 4
        for (uint stream = 0u; stream < 4u; ++stream) {
            __global const uchar* weights = base0 + (size_t)stream * stream_bytes + 2u + sub;
            ushort2 p_lo                  = vload2(0, (__global const ushort*)weights);
            ushort2 p_hi                  = vload2(0, (__global const ushort*)(weights + 4u * 34u));
            float4 w_lo                   = (float4)((float)(char)(p_lo.x & 0xFFu), (float)(char)(p_lo.x >> 8),
                (float)(char)(p_lo.y & 0xFFu), (float)(char)(p_lo.y >> 8));
            float4 w_hi                   = (float4)((float)(char)(p_hi.x & 0xFFu), (float)(char)(p_hi.x >> 8),
                (float)(char)(p_hi.y & 0xFFu), (float)(char)(p_hi.y >> 8));
            float2 scale                  = vload_half2(0, (__private const half*)&scales[stream]);
            float low                     = fma(scale.x, dot(w_lo, v_lo), 0.0f);
            gates[stream]                 = fma(scale.y, dot(w_hi, v_hi), low);
        }

        float g0 = herald_amd_gfx1200_mix_lane_zero(gates[0]);
        float g1 = herald_amd_gfx1200_mix_lane_zero(gates[1]);
        float g2 = herald_amd_gfx1200_mix_lane_zero(gates[2]);
        float g3 = herald_amd_gfx1200_mix_lane_zero(gates[3]);
        if (lane == 0u) {
            sum = fma(1.0f / (1.0f + exp(-g0)), rh[d], sum);
            sum = fma(1.0f / (1.0f + exp(-g1)), rh[(size_t)hidden_dim + d], sum);
            sum = fma(1.0f / (1.0f + exp(-g2)), rh[(size_t)hidden_dim * 2u + d], sum);
            sum = fma(1.0f / (1.0f + exp(-g3)), rh[(size_t)hidden_dim * 3u + d], sum);
        }
    } else {
        uint bpr      = lo_dim / 32u;
        uint blk_lane = lane >> 3;
        uint sub      = (lane & 7u) * 4u;
        for (uint s = 0u; s < hc_count; ++s) {
            __global const uchar* row_ptr
                = up_weights_q8_0 + (((size_t)s * (size_t)hidden_dim + (size_t)d) * (size_t)bpr * 34u);
            float acc = 0.0f;
            for (uint b = blk_lane; b < bpr; b += 4u) {
                float4 r4                     = vload4(0, lo_raw + b * 32u + sub) * inv_hc;
                float4 v4                     = r4 / (1.0f + exp(-r4));
                __global const uchar* blk_ptr = row_ptr + (size_t)b * 34u;
                float dq                      = vload_half(0, (__global const half*)blk_ptr);
                ushort2 p                     = vload2(0, (__global const ushort*)(blk_ptr + 2u + sub));
                float4 w4 = (float4)((float)(char)(p.x & 0xFFu), (float)(char)(p.x >> 8), (float)(char)(p.y & 0xFFu),
                    (float)(char)(p.y >> 8));
                acc       = fma(dq, dot(w4, v4), acc);
            }
            float gate = herald_amd_gfx1200_mix_lane_zero(acc);
            if (lane == 0u) {
                float sig = 1.0f / (1.0f + exp(-gate));
                sum       = fma(sig, rh[(size_t)s * (size_t)hidden_dim + (size_t)d], sum);
            }
        }
    }
    if (lane == 0u) {
        dst[(size_t)t * (size_t)hidden_dim + (size_t)d] = sum * inv_hc;
    }
}

/// @brief Wave32 RDNA 4 single-wave top-K MoE router (`num_experts <= 256`, `REQ-008`, `REQ-019`, `OCL-005`).
/// @details Zero LDS, zero barriers (`global = (32, batch), local = (32, 1)`). Keeps up to 8 experts per lane
///          in VGPRs and performs softmax + deterministic smallest-index tie-broken top-K via `ds_bpermute`.
/// @param[out] expert_ids Output expert indices `[batch, top_k]` uints.
/// @param[out] expert_weights Normalised routing weights `[batch, top_k]` floats.
/// @param[in] router_logits Input router logits `[batch, num_experts]`.
/// @param[in] num_experts Total expert count (`1 <= num_experts <= 256`).
/// @param[in] top_k Active experts selected (`1 <= top_k <= 16`).
/// @satisfies OCL-005-03
__kernel void herald_amd_gfx1200_moe_topk_router(__global uint* expert_ids, __global float* expert_weights,
    __global const float* router_logits, uint num_experts, uint top_k)
{
    uint lane                  = (uint)get_local_id(0);
    uint t                     = (uint)get_group_id(1);
    __global const float* r_in = router_logits + (size_t)t * (size_t)num_experts;
    __global uint* id_out      = expert_ids + (size_t)t * (size_t)top_k;
    __global float* w_out      = expert_weights + (size_t)t * (size_t)top_k;

    float p[8];
    float my_max = -INFINITY;
#pragma unroll
    for (uint j = 0u; j < 8u; ++j) {
        uint e  = lane + j * 32u;
        float v = (e < num_experts) ? r_in[e] : -INFINITY;
        p[j]    = v;
        if (v > my_max) {
            my_max = v;
        }
    }
    my_max = fmax(my_max, as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 16u) << 2), as_int(my_max))));
    my_max = fmax(my_max, as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 8u) << 2), as_int(my_max))));
    my_max = fmax(my_max, as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 4u) << 2), as_int(my_max))));
    my_max = fmax(my_max, as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 2u) << 2), as_int(my_max))));
    my_max = fmax(my_max, as_float(__builtin_amdgcn_ds_bpermute((int)((lane ^ 1u) << 2), as_int(my_max))));

    float my_sum = 0.0f;
#pragma unroll
    for (uint j = 0u; j < 8u; ++j) {
        uint e = lane + j * 32u;
        if (e < num_experts) {
            float ev = exp(p[j] - my_max);
            p[j]     = ev;
            my_sum += ev;
        } else {
            p[j] = -1.0f;
        }
    }
    float total   = herald_amd_gfx1200_wave32_sum(my_sum);
    float inv_sum = (total > 0.0f) ? (1.0f / total) : 0.0f;
#pragma unroll
    for (uint j = 0u; j < 8u; ++j) {
        uint e = lane + j * 32u;
        if (e < num_experts) {
            p[j] *= inv_sum;
        }
    }

    // OCL-005-03. Lane k retains rank k. Keep the serial FP32 addition order.
    float top_sum         = 0.0f;
    float selected_weight = 0.0f;
    uint selected_id      = 0u;
    for (uint k = 0u; k < top_k; ++k) {
        float bv = p[0];
        uint bi  = lane;
#pragma unroll
        for (uint j = 1u; j < 8u; ++j) {
            if (p[j] > bv) {
                bv = p[j];
                bi = lane + j * 32u;
            }
        }
#pragma unroll
        for (uint delta = 16u; delta > 0u; delta >>= 1) {
            uint partner = (lane ^ delta) << 2;
            float rv     = as_float(__builtin_amdgcn_ds_bpermute((int)partner, as_int(bv)));
            uint ri      = (uint)__builtin_amdgcn_ds_bpermute((int)partner, (int)bi);
            if (rv > bv || (rv == bv && ri < bi)) {
                bv = rv;
                bi = ri;
            }
        }
        // Constant subscripts keep the eight candidates in registers.
#pragma unroll
        for (uint j = 0u; j < 8u; ++j) {
            if (bi == lane + j * 32u) {
                p[j] = -1.0f;
            }
        }
        // Keep lane zero authoritative even for unordered comparisons.
        bv          = as_float(__builtin_amdgcn_readfirstlane(as_int(bv)));
        uint winner = (uint)__builtin_amdgcn_readfirstlane((int)bi);
        top_sum += bv;
        if (lane == k) {
            selected_id     = winner;
            selected_weight = bv;
        }
    }
    if (lane < top_k) {
        float inv_top = (top_sum > 0.0f) ? (1.0f / top_sum) : 0.0f;
        id_out[lane]  = selected_id;
        w_out[lane]   = selected_weight * inv_top;
    }
}

/// @brief Prepare one 128-wide DeltaNet value head per wave.
/// @details OCL-005-22 preserves cyclic head selection and the portable reduction tree.
///          OpenCL 1.2 section 6.12.2 defines the fused operations and square roots.
/// @param[out] q_out Normalised, scaled query vectors of shape `[num_v_heads, state_dim]`.
/// @param[out] k_out Normalised key vectors of shape `[num_v_heads, state_dim]`.
/// @param[out] v_out Value vectors copied per head of shape `[num_v_heads, state_dim]`.
/// @param[out] decay_out Per-head multiplicative state decay factor of length `num_v_heads`.
/// @param[out] beta_out Per-head delta-rule learning rate of length `num_v_heads`.
/// @param[in] conv_qkv Concatenated `[Q, K, V]` output of causal conv1d (`2 * num_k_heads * state_dim + num_v_heads *
/// state_dim`).
/// @param[in] alpha_raw Raw projection with at least `alpha_offset + num_v_heads` elements.
/// @param[in] beta_raw Raw per-head beta projection of length `num_v_heads`.
/// @param[in] dt_bias Learned per-head softplus bias of length `num_v_heads`.
/// @param[in] ssm_a Learned per-head negative log-decay multiplier of length `num_v_heads`.
/// @param[in] num_k_heads Number of key/query heads before cyclic tiling.
/// @param[in] num_v_heads Number of value/state heads.
/// @param[in] state_dim Vector dimension per head (`S`).
/// @param[in] eps Small positive epsilon inside L2-norm square root.
/// @param[in] alpha_offset Starting float element offset inside `alpha_raw`.
/// @satisfies OCL-005-22
__kernel void herald_amd_gfx1200_deltanet_prepare(__global float* q_out, __global float* k_out, __global float* v_out,
    __global float* decay_out, __global float* beta_out, __global const float* conv_qkv,
    __global const float* alpha_raw, __global const float* beta_raw, __global const float* dt_bias,
    __global const float* ssm_a, uint num_k_heads, uint num_v_heads, uint state_dim, float eps, uint alpha_offset)
{
    uint vh = (uint)get_group_id(0);
    if (vh >= num_v_heads || num_k_heads == 0u || state_dim != 128u || get_local_size(0) != 32u) {
        return;
    }
    uint lid = (uint)get_local_id(0);
    // Cyclic Q/K head mapping matches Qwen3.5 GGUF layout (num_v_heads is a multiple of num_k_heads).
    uint kh         = vh % num_k_heads;
    uint k_total    = num_k_heads * state_dim;
    uint q_src_base = kh * state_dim;
    uint k_src_base = k_total + kh * state_dim;
    uint v_src_base = 2u * k_total + vh * state_dim;
    uint dst_base   = vh * state_dim;

    float q[4];
    float k[4];
#pragma unroll
    for (uint i = 0u; i < 4u; ++i) {
        uint d = lid + 32u * i;
        q[i]   = conv_qkv[q_src_base + d];
        k[i]   = conv_qkv[k_src_base + d];
    }
    // OCL-005-22. Pair positions 64 apart before the original stride-32 addition.
    float q0    = fma(q[2], q[2], q[0] * q[0]);
    float q1    = fma(q[3], q[3], q[1] * q[1]);
    float k0    = fma(k[2], k[2], k[0] * k[0]);
    float k1    = fma(k[3], k[3], k[1] * k[1]);
    float q_sum = herald_amd_gfx1200_mix_lane_zero(q0 + q1);
    float k_sum = herald_amd_gfx1200_mix_lane_zero(k0 + k1);
    // Only lane zero has the complete ordered sum. Broadcast before normalisation.
    q_sum         = as_float(__builtin_amdgcn_readfirstlane(as_int(q_sum)));
    k_sum         = as_float(__builtin_amdgcn_readfirstlane(as_int(k_sum)));
    float q_scale = 1.0f / sqrt((float)state_dim);
    float q_inv   = q_scale / sqrt(q_sum + eps);
    float k_inv   = 1.0f / sqrt(k_sum + eps);
#pragma unroll
    for (uint i = 0u; i < 4u; ++i) {
        uint d              = lid + 32u * i;
        q_out[dst_base + d] = q[i] * q_inv;
        k_out[dst_base + d] = k[i] * k_inv;
        v_out[dst_base + d] = conv_qkv[v_src_base + d];
    }

    if (lid == 0u) {
        float x = alpha_raw[alpha_offset + vh] + dt_bias[vh];
        // Clamp softplus linearly above 20.0f to avoid exp(x) overflow while keeping error < 2e-9.
        float softplus = (x > 20.0f) ? x : log1p(exp(x));
        decay_out[vh]  = exp(ssm_a[vh] * softplus);
        beta_out[vh]   = 1.0f / (1.0f + exp(-beta_raw[vh]));
    }
}

/// @brief Wave32 RDNA 4 single-pass VGPR-resident Gated DeltaNet decode step (`head_dim == 128`, `REQ-008`, `REQ-019`,
/// `OCL-005-21`).
/// @details Keeps each head's 128x128 state tile in per-thread `float s[64]` registers across 256 lanes
///          (`global = num_heads * 256, local = 256`), reading and writing global state exactly once
///          instead of twice. The ds_bpermute instruction joins the two 64-row sums in one wave.
///          OpenCL 1.2 section 6.12.8 orders the shared key and query loads.
/// @param[out] out Output tensor `[num_heads, 128]` floats.
/// @param[in,out] state Recurrent state tensor `[num_heads, 128, 128]` floats.
/// @param[in] q Query vectors `[num_heads, 128]` floats.
/// @param[in] k Key vectors `[num_heads, 128]` floats.
/// @param[in] v Value vectors `[num_heads, 128]` floats.
/// @param[in] decay Per-head decay factors `[num_heads]`.
/// @param[in] beta Per-head update rates `[num_heads]`.
/// @param[in] num_heads Number of linear-attention heads.
/// @param[in] head_dim State dimension (must be `128`).
/// @satisfies OCL-005-21
__kernel void herald_amd_gfx1200_gated_deltanet_step(__global float* out, __global float* state,
    __global const float* q, __global const float* k, __global const float* v, __global const float* decay,
    __global const float* beta, uint num_heads, uint head_dim)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads || head_dim != 128u || get_local_size(0) != 256u) {
        return;
    }
    uint lid = (uint)get_local_id(0);
    // OCL-005-21. Each Wave32 owns sixteen columns. Lane pairs keep the original row order.
    uint lane       = lid & 31u;
    uint j          = (lid >> 5) * 16u + (lane & 15u);
    uint half_r     = lane >> 4;
    uint r_base     = half_r * 64u;
    int peer        = (int)((lane ^ 16u) * sizeof(float));
    size_t vec_base = (size_t)h * 128u;
    size_t s_base   = (size_t)h * (size_t)(128u * 128u);
    float g         = decay[h];
    float b         = beta[h];

    __local float k_loc[128];
    __local float q_loc[128];
    // Store the two halves in adjacent banks for each simultaneous pair of reads.
    uint index = lid & 127u;
    uint slot  = 2u * (index & 63u) + (index >> 6);
    if (lid < 128u) {
        k_loc[slot] = k[vec_base + index];
    } else {
        q_loc[slot] = q[vec_base + index];
    }
    float s[64];
#pragma unroll
    for (uint i = 0u; i < 64u; ++i) {
        s[i] = state[s_base + (size_t)(r_base + i) * 128u + (size_t)j];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    float pred_part = 0.0f;
#pragma unroll
    for (uint i = 0u; i < 64u; ++i) {
        pred_part = fma(s[i] * g, k_loc[2u * i + half_r], pred_part);
    }
    // Keep all lanes active for each exchange. Only the lower partner computes the correction.
    float other = as_float(__builtin_amdgcn_ds_bpermute(peer, as_int(pred_part)));
    float err   = 0.0f;
    if (half_r == 0u) {
        err = b * (v[vec_base + j] - (pred_part + other));
    }
    float b_err    = as_float(__builtin_amdgcn_ds_bpermute((int)((lane & 15u) * sizeof(float)), as_int(err)));
    float acc_part = 0.0f;
#pragma unroll
    for (uint i = 0u; i < 64u; ++i) {
        float sn                                                = fma(s[i], g, b_err * k_loc[2u * i + half_r]);
        state[s_base + (size_t)(r_base + i) * 128u + (size_t)j] = sn;
        acc_part                                                = fma(sn, q_loc[2u * i + half_r], acc_part);
    }
    float upper = as_float(__builtin_amdgcn_ds_bpermute(peer, as_int(acc_part)));
    if (half_r == 0u) {
        out[vec_base + j] = acc_part + upper;
    }
}

/// @brief Wave32 RDNA 4 fused HC residual inject and grouped RMSNorm (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Replaces the 7-barrier LDS tree reduction with a lane-zero sum in each wave and a
///          single 4-float cross-wave LDS barrier (`global = batch * hc_count * 128, local = 128`).
/// @param[in,out] res_hc Residual streams `[batch, hc_count * hidden_dim]` floats.
/// @param[out] norm_out Normalised residual streams `[batch, hc_count * hidden_dim]` floats.
/// @param[in] block_out Sublayer outputs `[batch, hidden_dim]` floats.
/// @param[in] lo_inject Bottleneck + inject logits `[batch, lo_dim + hc_count]` floats.
/// @param[in] norm_weight RMSNorm scale weights.
/// @param[in] lo_dim Offset to inject scalars inside each token's `lo_inject` slice.
/// @param[in] hc_count Number of residual streams.
/// @param[in] hidden_dim Per-stream width.
/// @param[in] weight_broadcast Non-zero when all streams share one weight vector.
/// @param[in] eps Positive numerical stability epsilon.
/// @param[in] weight_groups Number of repeating weight groups in `norm_weight`.
/// @param[in] batch Number of tokens.
/// @satisfies OCL-005-03
/// @satisfies OCL-005-11
__kernel void herald_amd_gfx1200_hc_residual_inject_and_norm(__global float* res_hc, __global float* norm_out,
    __global const float* block_out, __global const float* lo_inject, __global const float* norm_weight, uint lo_dim,
    uint hc_count, uint hidden_dim, uint weight_broadcast, float eps, uint weight_groups, uint batch)
{
    __local float wave_sums[4];
    uint g = (uint)get_group_id(0);
    if (g >= batch * hc_count) {
        return;
    }
    uint lid      = (uint)get_local_id(0);
    uint wave     = lid >> 5;
    uint lane     = lid & 31u;
    uint t        = g / hc_count;
    uint s        = g - t * hc_count;
    size_t base   = (size_t)g * (size_t)hidden_dim;
    size_t b_base = (size_t)t * (size_t)hidden_dim;
    uint w_base   = (weight_broadcast != 0u) ? 0u : ((g % weight_groups) * hidden_dim);
    float w       = 2.0f / (1.0f + exp(-lo_inject[(size_t)t * (size_t)(lo_dim + hc_count) + lo_dim + s]));

    if (hidden_dim == 2048u) {
        __global float* rp       = res_hc + base;
        __global float* np       = norm_out + base;
        __global const float* bp = block_out + b_base;
        __global const float* wp = norm_weight + w_base;
        float4 v0                = fma(w, vload4(lid, bp), vload4(lid, rp));
        float4 v1                = fma(w, vload4(lid + 128u, bp), vload4(lid + 128u, rp));
        float4 v2                = fma(w, vload4(lid + 256u, bp), vload4(lid + 256u, rp));
        float4 v3                = fma(w, vload4(lid + 384u, bp), vload4(lid + 384u, rp));
        vstore4(v0, lid, rp);
        vstore4(v1, lid + 128u, rp);
        vstore4(v2, lid + 256u, rp);
        vstore4(v3, lid + 384u, rp);
        float sum_sq = dot(v0, v0) + dot(v1, v1) + dot(v2, v2) + dot(v3, v3);
        sum_sq       = herald_amd_gfx1200_mix_lane_zero(sum_sq);
        if (lane == 0u) {
            wave_sums[wave] = sum_sq;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        float total_sq = (wave_sums[0] + wave_sums[1]) + (wave_sums[2] + wave_sums[3]);
        float inv      = rsqrt(total_sq * (1.0f / 2048.0f) + eps);
        vstore4(v0 * inv * vload4(lid, wp), lid, np);
        vstore4(v1 * inv * vload4(lid + 128u, wp), lid + 128u, np);
        vstore4(v2 * inv * vload4(lid + 256u, wp), lid + 256u, np);
        vstore4(v3 * inv * vload4(lid + 384u, wp), lid + 384u, np);
        return;
    }

    float sum_sq = 0.0f;
    for (uint i = lid; i < hidden_dim; i += 128u) {
        float v          = fma(w, block_out[b_base + i], res_hc[base + i]);
        res_hc[base + i] = v;
        sum_sq           = fma(v, v, sum_sq);
    }
    sum_sq = herald_amd_gfx1200_mix_lane_zero(sum_sq);
    if (lane == 0u) {
        wave_sums[wave] = sum_sq;
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    float total_sq = (wave_sums[0] + wave_sums[1]) + (wave_sums[2] + wave_sums[3]);
    float inv      = rsqrt(total_sq / (float)hidden_dim + eps);
    for (uint i = lid; i < hidden_dim; i += 128u) {
        norm_out[base + i] = res_hc[base + i] * inv * norm_weight[w_base + i];
    }
}

/// @brief Apply per-head normalisation and sigmoid gating in one wave.
/// @details `OCL-005-23` retains four activations per lane for a contiguous 128-wide head.
///          OpenCL 1.2 section 6.12.7 permits scalar alignment at the gate offset.
///          Each workgroup has 32 items. Other shapes retain the general loops.
/// @param[out] dst Output buffer (`num_heads * head_dim` floats; can alias `src`).
/// @param[in] src Input activation buffer (`num_heads * head_dim` floats).
/// @param[in] gate Pre-sigmoid gate buffer.
/// @param[in] weight Per-head RMSNorm gamma (`head_dim` floats).
/// @param[in] num_heads Number of heads (including batch multiplier).
/// @param[in] head_dim Elements per head.
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @param[in] gate_offset Starting float element offset inside `gate`.
/// @param[in] gate_row_stride Optional per-token row stride in `gate` (`0` = contiguous).
/// @param[in] heads_per_token Heads per token when `gate_row_stride > 0`.
/// @satisfies OCL-005-23
__kernel void herald_amd_gfx1200_head_rms_norm_sigmoid_mul(__global float* dst, __global const float* src,
    __global const float* gate, __global const float* weight, uint num_heads, uint head_dim, float eps,
    uint gate_offset, uint gate_row_stride, uint heads_per_token)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads || get_local_size(0) != 32u) {
        return;
    }
    uint lane   = (uint)get_local_id(0);
    size_t base = (size_t)h * (size_t)head_dim;
    if (head_dim == 128u && gate_row_stride == 0u) {
        // OCL-005-23. Each lane owns its vector even when the output replaces the input.
        float4 activation = vload4(lane, src + base);
        float4 logits     = vload4(lane, gate + base + gate_offset);
        float4 scale      = vload4(lane, weight);
        // The sparse reduction preserves the original butterfly partner in every lane.
        float sum  = herald_amd_gfx1200_sparse_sum(dot(activation, activation));
        float inv  = rsqrt(sum / 128.0f + eps);
        float4 sig = 1.0f / (1.0f + exp(-logits));
        vstore4(activation * inv * scale * sig, lane, dst + base);
        return;
    }

    size_t g_base = (gate_row_stride > 0u && heads_per_token > 0u)
        ? ((size_t)(h / heads_per_token) * (size_t)gate_row_stride + (size_t)gate_offset
              + (size_t)(h % heads_per_token) * (size_t)head_dim)
        : ((size_t)gate_offset + base);

    if ((head_dim & 3u) == 0u) {
        uint hd4                  = head_dim >> 2;
        __global const float4* s4 = (__global const float4*)(src + base);
        __global const float4* g4 = (__global const float4*)(gate + g_base);
        __global const float4* w4 = (__global const float4*)weight;
        __global float4* d4       = (__global float4*)(dst + base);
        float sum_sq              = 0.0f;
        for (uint i = lane; i < hd4; i += 32u) {
            float4 v = s4[i];
            sum_sq += dot(v, v);
        }
        sum_sq        = herald_amd_gfx1200_wave32_sum(sum_sq);
        float inv_rms = rsqrt(sum_sq / (float)head_dim + eps);
        for (uint i = lane; i < hd4; i += 32u) {
            float4 sig = 1.0f / (1.0f + exp(-g4[i]));
            d4[i]      = s4[i] * inv_rms * w4[i] * sig;
        }
        return;
    }

    float sum_sq = 0.0f;
    for (uint i = lane; i < head_dim; i += 32u) {
        float v = src[base + i];
        sum_sq  = fma(v, v, sum_sq);
    }
    sum_sq        = herald_amd_gfx1200_wave32_sum(sum_sq);
    float inv_rms = rsqrt(sum_sq / (float)head_dim + eps);
    for (uint i = lane; i < head_dim; i += 32u) {
        float sig     = 1.0f / (1.0f + exp(-gate[g_base + i]));
        dst[base + i] = src[base + i] * inv_rms * weight[i] * sig;
    }
}

/// @brief Wave32 RDNA 4 tiny-batch (`2 <= batch <= 4`) `F16` GEMM sharing weight reads (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details One Wave32 (`local = 32`) computes one output row across up to 4 tokens simultaneously,
///          loading each `half` weight element once and reducing via `ds_bpermute` with zero LDS.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major FP16 weight tensor `[rows, cols]`.
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (`> 0`).
/// @param[in] batch Number of tokens (`2 <= batch <= 4`).
/// @satisfies OCL-005-03
__kernel void herald_amd_gfx1200_matmat_small_f16(
    __global float* dst, __global const half* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint lane                 = (uint)get_local_id(0);
    __global const half* wrow = weights + (size_t)r * (size_t)cols;
    float acc0                = 0.0f;
    float acc1                = 0.0f;
    float acc2                = 0.0f;
    float acc3                = 0.0f;
    for (uint c = lane; c < cols; c += 32u) {
        float w = (float)wrow[c];
        acc0    = fma(w, mat[c], acc0);
        if (batch > 1u) {
            acc1 = fma(w, mat[(size_t)cols + c], acc1);
        }
        if (batch > 2u) {
            acc2 = fma(w, mat[(size_t)cols * 2u + c], acc2);
        }
        if (batch > 3u) {
            acc3 = fma(w, mat[(size_t)cols * 3u + c], acc3);
        }
    }
    acc0 = herald_amd_gfx1200_wave32_sum(acc0);
    if (batch > 1u) {
        acc1 = herald_amd_gfx1200_wave32_sum(acc1);
    }
    if (batch > 2u) {
        acc2 = herald_amd_gfx1200_wave32_sum(acc2);
    }
    if (batch > 3u) {
        acc3 = herald_amd_gfx1200_wave32_sum(acc3);
    }
    if (lane == 0u) {
        dst[r] = acc0;
        if (batch > 1u) {
            dst[(size_t)rows + r] = acc1;
        }
        if (batch > 2u) {
            dst[(size_t)rows * 2u + r] = acc2;
        }
        if (batch > 3u) {
            dst[(size_t)rows * 3u + r] = acc3;
        }
    }
}

/// @brief Native RDNA 4 `v_wmma_f32_16x16x16_f16` batched `F16` GEMM `dst = mat * weights^T` (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details Uses a `64x64x64` workgroup tile across 4 Wave32s (`global = (ceil(rows/64)*128, ceil(batch/64)), local =
/// (128, 1)`).
///          Loads `half` weights directly into bank-conflict-free LDS (`Bs[64][72]`) and converts FP32 activations into
///          `As[64][72]`.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major FP16 weight tensor `[rows, cols]`.
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output columns (weight rows).
/// @param[in] cols Inner dimension (must be a multiple of `16`).
/// @param[in] batch Number of prompt tokens in the batch.
/// @satisfies OCL-005-03
__kernel void herald_amd_gfx1200_matmat_wmma_f16(
    __global float* dst, __global const half* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint wg_r   = (uint)get_group_id(0) * 64u;
    uint wg_t   = (uint)get_group_id(1) * 64u;
    uint lid    = (uint)get_local_id(0);
    uint wid    = lid >> 5;
    uint lane   = lid & 31u;
    uint lane16 = lane & 15u;
    uint hgrp   = lane >> 4;
    uint wt     = wid >> 1;
    uint wr     = wid & 1u;

    // Stride 72 halfs (144 bytes) keeps every row 16-byte aligned and avoids LDS bank conflicts on vload8.
    __local half As[64][72];
    __local half Bs[64][72];

    float8 acc00 = (float8)(0.0f);
    float8 acc01 = (float8)(0.0f);
    float8 acc10 = (float8)(0.0f);
    float8 acc11 = (float8)(0.0f);

    uint at = lid >> 1;
    uint ak = (lid & 1u) * 32u;
    uint gt = wg_t + at;
    uint gr = wg_r + at;

    for (uint k_base = 0u; k_base < cols; k_base += 64u) {
        if (gt < batch) {
            __global const float* mp = mat + (size_t)gt * (size_t)cols + k_base + ak;
            uint rem                 = (k_base + ak < cols) ? (cols - (k_base + ak)) : 0u;
            if (rem >= 32u) {
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    float4 v = vload4(i, mp);
                    vstore4(convert_half4(v), 0, &As[at][ak + i * 4u]);
                }
            } else {
                for (uint i = 0u; i < 32u; ++i) {
                    As[at][ak + i] = (i < rem) ? (half)mp[i] : 0.0h;
                }
            }
        } else {
            half4 z = (half4)(0.0h);
#pragma unroll
            for (uint i = 0u; i < 8u; ++i) {
                vstore4(z, 0, &As[at][ak + i * 4u]);
            }
        }

        if (gr < rows) {
            __global const half* wp = weights + (size_t)gr * (size_t)cols + k_base + ak;
            uint rem                = (k_base + ak < cols) ? (cols - (k_base + ak)) : 0u;
            if (rem >= 32u) {
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    half4 v = vload4(i, wp);
                    vstore4(v, 0, &Bs[at][ak + i * 4u]);
                }
            } else {
                for (uint i = 0u; i < 32u; ++i) {
                    Bs[at][ak + i] = (i < rem) ? wp[i] : 0.0h;
                }
            }
        } else {
            half4 z = (half4)(0.0h);
#pragma unroll
            for (uint i = 0u; i < 8u; ++i) {
                vstore4(z, 0, &Bs[at][ak + i * 4u]);
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        uint k_lim = (k_base + 64u <= cols) ? 64u : (cols - k_base);
        for (uint kk = 0u; kk < k_lim; kk += 16u) {
            uint k_off = kk + hgrp * 8u;
            half8 a0   = vload8(0, &As[wt * 32u + lane16][k_off]);
            half8 a1   = vload8(0, &As[wt * 32u + 16u + lane16][k_off]);
            half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
            half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
            acc00      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b0, acc00);
            acc01      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b1, acc01);
            acc10      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b0, acc10);
            acc11      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b1, acc11);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    uint t0 = wg_t + wt * 32u + hgrp * 8u;
    uint r0 = wg_r + wr * 32u + lane16;
    herald_amd_gfx1200_store_wmma_tile(dst, acc00, t0, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc01, t0, r0 + 16u, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc10, t0 + 16u, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc11, t0 + 16u, r0 + 16u, rows, batch);
}

/// @brief Native RDNA 4 `v_wmma_f32_16x16x16_f16` batched `Q4_K` GEMM `dst = mat * weights^T` (`REQ-008`, `REQ-009`,
/// `OCL-005`).
/// @details Uses a `64x64x64` workgroup tile across 4 Wave32s (`global = (ceil(rows/64)*128, ceil(batch/64)), local =
/// (128, 1)`).
///          Each super-block is processed in 4 `BK=64` stages (8 barriers/super-block vs 16 in `generic/Quant.cl`).
///          Dequantizes `Q4_K` into `half` LDS (`Bs[64][72]`, bank-conflict-free `vload8`) using 32-bit `uint4` loads.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q4_K` weight tensor (`rows * (cols / 256) * 144` bytes).
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output columns (weight rows).
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @param[in] batch Number of prompt tokens in the batch.
/// @satisfies OCL-005-03
__kernel void herald_amd_gfx1200_matmat_wmma_q4_k(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint wg_r   = (uint)get_group_id(0) * 64u;
    uint wg_t   = (uint)get_group_id(1) * 64u;
    uint lid    = (uint)get_local_id(0);
    uint wid    = lid >> 5;
    uint lane   = lid & 31u;
    uint lane16 = lane & 15u;
    uint hgrp   = lane >> 4;
    uint wt     = wid >> 1;
    uint wr     = wid & 1u;

    // Stride 72 halfs (144 bytes) keeps every row 16-byte aligned and avoids LDS bank conflicts on vload8.
    __local half As[64][72];
    __local half Bs[64][72];

    float8 acc00 = (float8)(0.0f);
    float8 acc01 = (float8)(0.0f);
    float8 acc10 = (float8)(0.0f);
    float8 acc11 = (float8)(0.0f);

    uint bpr     = cols / 256u;
    uint lr      = lid >> 1;
    uint bk_half = (lid & 1u) * 16u;
    uint gr      = wg_r + lr;
    uint at      = lid >> 1;
    uint ak      = (lid & 1u) * 32u;
    uint gt      = wg_t + at;

    for (uint b = 0u; b < bpr; ++b) {
        __global const uchar* blk = (gr < rows) ? (weights + ((size_t)gr * (size_t)bpr + (size_t)b) * 144u) : weights;
        float d                   = (gr < rows) ? vload_half(0, (__global const half*)blk) : 0.0f;
        float dmin                = (gr < rows) ? vload_half(1, (__global const half*)blk) : 0.0f;
        __global const uint* sc_u = (__global const uint*)(blk + 4u);
        uint s0                   = (gr < rows) ? sc_u[0] : 0u;
        uint s1                   = (gr < rows) ? sc_u[1] : 0u;
        uint s2                   = (gr < rows) ? sc_u[2] : 0u;

        float ds[8];
        float dm[8];
#pragma unroll
        for (uint sb = 0u; sb < 8u; ++sb) {
            uint sc = 0u;
            uint mn = 0u;
            if (sb < 4u) {
                uint sh = sb * 8u;
                sc      = (s0 >> sh) & 63u;
                mn      = (s1 >> sh) & 63u;
            } else {
                uint j  = sb - 4u;
                uint b2 = (s2 >> (j * 8u)) & 0xFFu;
                sc      = (b2 & 0x0Fu) | (((s0 >> (j * 8u + 6u)) & 3u) << 4);
                mn      = (b2 >> 4) | (((s1 >> (j * 8u + 6u)) & 3u) << 4);
            }
            ds[sb] = d * (float)sc;
            dm[sb] = -(dmin * (float)mn);
        }

        for (uint ch = 0u; ch < 4u; ++ch) {
            uint k_base = b * 256u + ch * 64u;
            if (gt < batch) {
                __global const float* mp = mat + (size_t)gt * (size_t)cols + k_base + ak;
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    float4 v = vload4(i, mp);
                    vstore4(convert_half4(v), 0, &As[at][ak + i * 4u]);
                }
            } else {
                half4 z = (half4)(0.0h);
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    vstore4(z, 0, &As[at][ak + i * 4u]);
                }
            }

            if (gr < rows) {
                // Q4_K block size (144) is 4-byte aligned, so uint4 loads are always safe.
                uint4 qv      = vload4(0, (__global const uint*)(blk + 16u + ch * 32u + bk_half));
                float d0      = ds[ch * 2u];
                float m0      = dm[ch * 2u];
                float d1      = ds[ch * 2u + 1u];
                float m1      = dm[ch * 2u + 1u];
                uint words[4] = { qv.x, qv.y, qv.z, qv.w };
#pragma unroll
                for (uint w = 0u; w < 4u; ++w) {
                    uint wd  = words[w];
                    half4 lo = (half4)((half)fma(d0, (float)(wd & 0x0Fu), m0),
                        (half)fma(d0, (float)((wd >> 8) & 0x0Fu), m0), (half)fma(d0, (float)((wd >> 16) & 0x0Fu), m0),
                        (half)fma(d0, (float)((wd >> 24) & 0x0Fu), m0));
                    half4 hi = (half4)((half)fma(d1, (float)((wd >> 4) & 0x0Fu), m1),
                        (half)fma(d1, (float)((wd >> 12) & 0x0Fu), m1), (half)fma(d1, (float)((wd >> 20) & 0x0Fu), m1),
                        (half)fma(d1, (float)((wd >> 28) & 0x0Fu), m1));
                    vstore4(lo, 0, &Bs[lr][bk_half + w * 4u]);
                    vstore4(hi, 0, &Bs[lr][32u + bk_half + w * 4u]);
                }
            } else {
                half4 z = (half4)(0.0h);
#pragma unroll
                for (uint w = 0u; w < 4u; ++w) {
                    vstore4(z, 0, &Bs[lr][bk_half + w * 4u]);
                    vstore4(z, 0, &Bs[lr][32u + bk_half + w * 4u]);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);

#pragma unroll
            for (uint kk = 0u; kk < 64u; kk += 16u) {
                uint k_off = kk + hgrp * 8u;
                half8 a0   = vload8(0, &As[wt * 32u + lane16][k_off]);
                half8 a1   = vload8(0, &As[wt * 32u + 16u + lane16][k_off]);
                half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                acc00      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b0, acc00);
                acc01      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b1, acc01);
                acc10      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b0, acc10);
                acc11      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b1, acc11);
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
    }

    uint t0 = wg_t + wt * 32u + hgrp * 8u;
    uint r0 = wg_r + wr * 32u + lane16;
    herald_amd_gfx1200_store_wmma_tile(dst, acc00, t0, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc01, t0, r0 + 16u, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc10, t0 + 16u, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc11, t0 + 16u, r0 + 16u, rows, batch);
}

/// @brief Native RDNA 4 `v_wmma_f32_16x16x16_f16` batched `Q5_K` GEMM `dst = mat * weights^T` (`REQ-008`, `REQ-009`,
/// `OCL-005`).
/// @details Uses the same `64x64x64` Wave32 WMMA tile layout as `herald_amd_gfx1200_matmat_wmma_q4_k`.
///          Loads the `32`-byte `qh` high-bit plane once per 176-byte super-block via `uint4`.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q5_K` weight tensor (`rows * (cols / 256) * 176` bytes).
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output columns (weight rows).
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @param[in] batch Number of prompt tokens in the batch.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_matmat_wmma_q5_k(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint wg_r   = (uint)get_group_id(0) * 64u;
    uint wg_t   = (uint)get_group_id(1) * 64u;
    uint lid    = (uint)get_local_id(0);
    uint wid    = lid >> 5;
    uint lane   = lid & 31u;
    uint lane16 = lane & 15u;
    uint hgrp   = lane >> 4;
    uint wt     = wid >> 1;
    uint wr     = wid & 1u;

    __local half As[64][72];
    __local half Bs[64][72];

    float8 acc00 = (float8)(0.0f);
    float8 acc01 = (float8)(0.0f);
    float8 acc10 = (float8)(0.0f);
    float8 acc11 = (float8)(0.0f);

    uint bpr     = cols / 256u;
    uint lr      = lid >> 1;
    uint bk_half = (lid & 1u) * 16u;
    uint gr      = wg_r + lr;
    uint at      = lid >> 1;
    uint ak      = (lid & 1u) * 32u;
    uint gt      = wg_t + at;

    for (uint b = 0u; b < bpr; ++b) {
        __global const uchar* blk = (gr < rows) ? (weights + ((size_t)gr * (size_t)bpr + (size_t)b) * 176u) : weights;
        float d                   = (gr < rows) ? vload_half(0, (__global const half*)blk) : 0.0f;
        float dmin                = (gr < rows) ? vload_half(1, (__global const half*)blk) : 0.0f;
        __global const uint* sc_u = (__global const uint*)(blk + 4u);
        uint s0                   = (gr < rows) ? sc_u[0] : 0u;
        uint s1                   = (gr < rows) ? sc_u[1] : 0u;
        uint s2                   = (gr < rows) ? sc_u[2] : 0u;
        uint4 qh4                 = (gr < rows) ? vload4(0, (__global const uint*)(blk + 16u + bk_half)) : (uint4)(0u);
        uint qh_words[4]          = { qh4.x, qh4.y, qh4.z, qh4.w };

        float ds[8];
        float dm[8];
#pragma unroll
        for (uint sb = 0u; sb < 8u; ++sb) {
            uint sc = 0u;
            uint mn = 0u;
            if (sb < 4u) {
                uint sh = sb * 8u;
                sc      = (s0 >> sh) & 63u;
                mn      = (s1 >> sh) & 63u;
            } else {
                uint j  = sb - 4u;
                uint b2 = (s2 >> (j * 8u)) & 0xFFu;
                sc      = (b2 & 0x0Fu) | (((s0 >> (j * 8u + 6u)) & 3u) << 4);
                mn      = (b2 >> 4) | (((s1 >> (j * 8u + 6u)) & 3u) << 4);
            }
            ds[sb] = d * (float)sc;
            dm[sb] = -(dmin * (float)mn);
        }

        for (uint ch = 0u; ch < 4u; ++ch) {
            uint k_base = b * 256u + ch * 64u;
            if (gt < batch) {
                __global const float* mp = mat + (size_t)gt * (size_t)cols + k_base + ak;
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    float4 v = vload4(i, mp);
                    vstore4(convert_half4(v), 0, &As[at][ak + i * 4u]);
                }
            } else {
                half4 z = (half4)(0.0h);
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    vstore4(z, 0, &As[at][ak + i * 4u]);
                }
            }

            if (gr < rows) {
                uint4 ql4        = vload4(0, (__global const uint*)(blk + 48u + ch * 32u + bk_half));
                uint ql_words[4] = { ql4.x, ql4.y, ql4.z, ql4.w };
                uint bit0        = ch * 2u;
                uint bit1        = bit0 + 1u;
                float d0         = ds[bit0];
                float m0         = dm[bit0];
                float d1         = ds[bit1];
                float m1         = dm[bit1];
#pragma unroll
                for (uint w = 0u; w < 4u; ++w) {
                    uint wd   = ql_words[w];
                    uint hd   = qh_words[w];
                    uint q0_0 = (wd & 0x0Fu) | ((((hd >> 0) >> bit0) & 1u) << 4);
                    uint q0_1 = ((wd >> 8) & 0x0Fu) | ((((hd >> 8) >> bit0) & 1u) << 4);
                    uint q0_2 = ((wd >> 16) & 0x0Fu) | ((((hd >> 16) >> bit0) & 1u) << 4);
                    uint q0_3 = ((wd >> 24) & 0x0Fu) | ((((hd >> 24) >> bit0) & 1u) << 4);
                    uint q1_0 = ((wd >> 4) & 0x0Fu) | ((((hd >> 0) >> bit1) & 1u) << 4);
                    uint q1_1 = ((wd >> 12) & 0x0Fu) | ((((hd >> 8) >> bit1) & 1u) << 4);
                    uint q1_2 = ((wd >> 20) & 0x0Fu) | ((((hd >> 16) >> bit1) & 1u) << 4);
                    uint q1_3 = ((wd >> 28) & 0x0Fu) | ((((hd >> 24) >> bit1) & 1u) << 4);
                    vstore4((half4)((half)fma(d0, (float)q0_0, m0), (half)fma(d0, (float)q0_1, m0),
                                (half)fma(d0, (float)q0_2, m0), (half)fma(d0, (float)q0_3, m0)),
                        0, &Bs[lr][bk_half + w * 4u]);
                    vstore4((half4)((half)fma(d1, (float)q1_0, m1), (half)fma(d1, (float)q1_1, m1),
                                (half)fma(d1, (float)q1_2, m1), (half)fma(d1, (float)q1_3, m1)),
                        0, &Bs[lr][32u + bk_half + w * 4u]);
                }
            } else {
                half4 z = (half4)(0.0h);
#pragma unroll
                for (uint w = 0u; w < 4u; ++w) {
                    vstore4(z, 0, &Bs[lr][bk_half + w * 4u]);
                    vstore4(z, 0, &Bs[lr][32u + bk_half + w * 4u]);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);

#pragma unroll
            for (uint kk = 0u; kk < 64u; kk += 16u) {
                uint k_off = kk + hgrp * 8u;
                half8 a0   = vload8(0, &As[wt * 32u + lane16][k_off]);
                half8 a1   = vload8(0, &As[wt * 32u + 16u + lane16][k_off]);
                half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                acc00      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b0, acc00);
                acc01      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b1, acc01);
                acc10      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b0, acc10);
                acc11      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b1, acc11);
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
    }

    uint t0 = wg_t + wt * 32u + hgrp * 8u;
    uint r0 = wg_r + wr * 32u + lane16;
    herald_amd_gfx1200_store_wmma_tile(dst, acc00, t0, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc01, t0, r0 + 16u, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc10, t0 + 16u, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc11, t0 + 16u, r0 + 16u, rows, batch);
}

/// @brief Native RDNA 4 `v_wmma_f32_16x16x16_f16` batched `Q6_K` GEMM `dst = mat * weights^T` (`REQ-008`, `REQ-009`,
/// `OCL-005`).
/// @details Uses the same `64x64x64` Wave32 WMMA tile layout as `herald_amd_gfx1200_matmat_wmma_q4_k`.
///          Uses byte (`uchar`) loads for `ql`/`qh` because `Q6_K` super-blocks are `210` bytes (2-byte aligned).
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q6_K` weight tensor (`rows * (cols / 256) * 210` bytes).
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output columns (weight rows).
/// @param[in] cols Inner dimension (must be a multiple of `256`).
/// @param[in] batch Number of prompt tokens in the batch.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_matmat_wmma_q6_k(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint wg_r   = (uint)get_group_id(0) * 64u;
    uint wg_t   = (uint)get_group_id(1) * 64u;
    uint lid    = (uint)get_local_id(0);
    uint wid    = lid >> 5;
    uint lane   = lid & 31u;
    uint lane16 = lane & 15u;
    uint hgrp   = lane >> 4;
    uint wt     = wid >> 1;
    uint wr     = wid & 1u;

    __local half As[64][72];
    __local half Bs[64][72];

    float8 acc00 = (float8)(0.0f);
    float8 acc01 = (float8)(0.0f);
    float8 acc10 = (float8)(0.0f);
    float8 acc11 = (float8)(0.0f);

    uint bpr     = cols / 256u;
    uint lr      = lid >> 1;
    uint sc_sub  = lid & 1u;
    uint bk_half = sc_sub * 16u;
    uint gr      = wg_r + lr;
    uint at      = lid >> 1;
    uint ak      = (lid & 1u) * 32u;
    uint gt      = wg_t + at;

    for (uint b = 0u; b < bpr; ++b) {
        __global const uchar* blk = (gr < rows) ? (weights + ((size_t)gr * (size_t)bpr + (size_t)b) * 210u) : weights;
        float d                   = (gr < rows) ? vload_half(104, (__global const half*)blk) : 0.0f;
        __global const uchar* ql  = blk;
        __global const uchar* qh  = blk + 128u;
        __global const char* sc   = (__global const char*)(blk + 192u);

        for (uint ch = 0u; ch < 4u; ++ch) {
            uint k_base = b * 256u + ch * 64u;
            if (gt < batch) {
                __global const float* mp = mat + (size_t)gt * (size_t)cols + k_base + ak;
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    float4 v = vload4(i, mp);
                    vstore4(convert_half4(v), 0, &As[at][ak + i * 4u]);
                }
            } else {
                half4 z = (half4)(0.0h);
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    vstore4(z, 0, &As[at][ak + i * 4u]);
                }
            }

            if (gr < rows) {
                uint n       = ch >> 1;
                uint use_hi  = ch & 1u;
                uint q_part0 = use_hi * 2u;
                uint q_part1 = q_part0 + 1u;
                uint qh_sh0  = q_part0 * 2u;
                uint qh_sh1  = q_part1 * 2u;
                float d0     = d * (float)sc[n * 8u + q_part0 * 2u + sc_sub];
                float d1     = d * (float)sc[n * 8u + q_part1 * 2u + sc_sub];
#pragma unroll
                for (uint i = 0u; i < 16u; ++i) {
                    // Q6_K super-blocks are 210 bytes (2-byte aligned); use byte loads.
                    uchar ql0                 = ql[n * 64u + bk_half + i];
                    uchar ql1                 = ql[n * 64u + 32u + bk_half + i];
                    uchar qhv                 = qh[n * 32u + bk_half + i];
                    uint lo0                  = use_hi ? (ql0 >> 4) : (ql0 & 0x0Fu);
                    uint lo1                  = use_hi ? (ql1 >> 4) : (ql1 & 0x0Fu);
                    int q6_0                  = (int)(lo0 | (((qhv >> qh_sh0) & 3u) << 4)) - 32;
                    int q6_1                  = (int)(lo1 | (((qhv >> qh_sh1) & 3u) << 4)) - 32;
                    Bs[lr][bk_half + i]       = (half)(d0 * (float)q6_0);
                    Bs[lr][32u + bk_half + i] = (half)(d1 * (float)q6_1);
                }
            } else {
                half4 z = (half4)(0.0h);
#pragma unroll
                for (uint w = 0u; w < 4u; ++w) {
                    vstore4(z, 0, &Bs[lr][bk_half + w * 4u]);
                    vstore4(z, 0, &Bs[lr][32u + bk_half + w * 4u]);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);

#pragma unroll
            for (uint kk = 0u; kk < 64u; kk += 16u) {
                uint k_off = kk + hgrp * 8u;
                half8 a0   = vload8(0, &As[wt * 32u + lane16][k_off]);
                half8 a1   = vload8(0, &As[wt * 32u + 16u + lane16][k_off]);
                half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                acc00      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b0, acc00);
                acc01      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b1, acc01);
                acc10      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b0, acc10);
                acc11      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b1, acc11);
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
    }

    uint t0 = wg_t + wt * 32u + hgrp * 8u;
    uint r0 = wg_r + wr * 32u + lane16;
    herald_amd_gfx1200_store_wmma_tile(dst, acc00, t0, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc01, t0, r0 + 16u, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc10, t0 + 16u, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc11, t0 + 16u, r0 + 16u, rows, batch);
}

/// @brief Multiply batched inputs by packed Q8_0 rows on RDNA 4.
/// @details Each 128-item group produces a 64 by 64 tile with four Wave32 matrix operations per inner step.
///          Eight adjacent lanes share a row. Each lane supplies eight columns for four rows (OCL-005-25).
///          Keep the original half conversions and ordered 16-column products (AMD RDNA 4 instruction set, WMMA).
///          Launch with local size (128, 1) and one group per tile. Zero-fill partial rows and tokens.
/// @param[out] dst Token-major output matrix `[batch, rows]` floats.
/// @param[in] weights Row-major `Q8_0` weight tensor (`rows * (cols / 32) * 34` bytes).
/// @param[in] mat Token-major FP32 input matrix `[batch, cols]` floats.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (must be a multiple of `64`).
/// @param[in] batch Number of tokens in the batch.
/// @satisfies OCL-005-25
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_matmat_wmma_q8_0(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint wg_r   = (uint)get_group_id(0) * 64u;
    uint wg_t   = (uint)get_group_id(1) * 64u;
    uint lid    = (uint)get_local_id(0);
    uint wave   = lid >> 5;
    uint lane   = lid & 31u;
    uint lane16 = lane & 15u;
    uint hgrp   = lane >> 4;
    uint wt     = wave >> 1;
    uint wr     = wave & 1u;

    __local half8 As[64][8];
    __local half8 Bs[64][8];

    float8 acc00 = (float8)(0.0f);
    float8 acc01 = (float8)(0.0f);
    float8 acc10 = (float8)(0.0f);
    float8 acc11 = (float8)(0.0f);

    uint part  = lid & 7u;
    uint first = lid >> 3;
    // OCL-005-25. Rotate the eight vector slots to spread reads from successive rows across local memory banks.
    uint slot = (first + part) & 7u;
    for (uint k_base = 0u; k_base < cols; k_base += 64u) {
#pragma unroll
        for (uint row = first; row < 64u; row += 16u) {
            uint gt       = wg_t + row;
            uint gr       = wg_r + row;
            half8 values  = (half8)(0.0h);
            half8 decoded = (half8)(0.0h);
            if (gt < batch) {
                values = convert_half8(vload8(part, mat + (size_t)gt * cols + k_base));
            }
            if (gr < rows) {
                size_t block              = (size_t)gr * (cols / 32u) + k_base / 32u + (part >> 2);
                __global const uchar* blk = weights + block * 34u;
                half d                    = (half)vload_half(0, (__global const half*)blk);
                // OpenCL C 1.2 section 6.12.7. The packed payload only guarantees two-byte alignment.
                char8 q = as_char8(vload4(part & 3u, (__global const ushort*)(blk + 2u)));
                decoded = convert_half8(q) * d;
            }
            As[row][slot] = values;
            Bs[row][slot] = decoded;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

#pragma unroll
        for (uint kk = 0u; kk < 8u; kk += 2u) {
            // All four operand rows differ from lane16 by multiples of 16, so they share the rotation.
            uint src = (lane16 + kk + hgrp) & 7u;
            half8 a0 = As[wt * 32u + lane16][src];
            half8 a1 = As[wt * 32u + 16u + lane16][src];
            half8 b0 = Bs[wr * 32u + lane16][src];
            half8 b1 = Bs[wr * 32u + 16u + lane16][src];
            acc00    = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b0, acc00);
            acc01    = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b1, acc01);
            acc10    = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b0, acc10);
            acc11    = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b1, acc11);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    uint t0 = wg_t + wt * 32u + hgrp * 8u;
    uint r0 = wg_r + wr * 32u + lane16;
    herald_amd_gfx1200_store_wmma_tile(dst, acc00, t0, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc01, t0, r0 + 16u, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc10, t0 + 16u, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc11, t0 + 16u, r0 + 16u, rows, batch);
}

// ============================================================================
// RDNA 4 Wave32 Sparse MoE Kernels (REQ-008, REQ-019, OCL-002, OCL-005)
// ============================================================================

/// @brief Wave32 expert-indexed `Q4_K` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-002`, `OCL-005`).
/// @details Uses inline 32-bit scale decoding, coalesced 128-byte nibble loads, `vload4` activations,
///          factored `dmin * m * sum(v)`, and register-only `ds_bpermute` Wave32 reduction (zero LDS).
///          Launch as `global = (rows * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights Contiguous 3D `Q4_K` expert weight tensor bytes.
/// @param[in] x Input activation buffer (`[active, cols]` indexed by `k / x_group_size`, else `[cols]`).
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_moe_matvec_q4_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    uint e                        = expert_ids[k];
    uint chunk                    = l >> 3;
    uint sub                      = (l & 7u) * 4u;
    uint blocks_per_row           = cols / 256u;
    __global const uchar* row_ptr = weights + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 144u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc                     = 0.0f;

    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 144u;
        float d                   = vload_half(0, (__global const half*)blk);
        float dmin                = vload_half(1, (__global const half*)blk);
        uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
        uint q4w     = ((__global const uint*)(blk + 16u))[l];
        uint v_off   = b * 256u + chunk * 64u + sub;
        float4 vlo   = vload4(0, v + v_off);
        float4 vhi   = vload4(0, v + v_off + 32u);
        float4 wlo   = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
            (float)((q4w >> 24) & 0x0Fu));
        float4 whi   = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu), (float)((q4w >> 20) & 0x0Fu),
            (float)((q4w >> 28) & 0x0Fu));
        float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
        acc          = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc));
        acc          = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc));
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Wave32 expert-indexed `Q5_K` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-002`, `OCL-005`).
/// @details Uses inline 32-bit scale decoding, coalesced `qhw` (`blk + 16u`) and `qlw` (`blk + 48u`)
///          loads, `vload4` activations, factored `dmin * m * sum(v)`, and register-only `ds_bpermute` reduction.
///          Launch as `global = (rows * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights Contiguous 3D `Q5_K` expert weight tensor bytes.
/// @param[in] x Input activation buffer (`[active, cols]` indexed by `k / x_group_size`, else `[cols]`).
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_moe_matvec_q5_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    uint e                        = expert_ids[k];
    uint chunk                    = l >> 3;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint sh0                      = chunk * 2u;
    uint sh1                      = sh0 + 1u;
    uint blocks_per_row           = cols / 256u;
    __global const uchar* row_ptr = weights + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 176u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc                     = 0.0f;

    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 176u;
        float d                   = vload_half(0, (__global const half*)blk);
        float dmin                = vload_half(1, (__global const half*)blk);
        uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
        uint qhw     = ((__global const uint*)(blk + 16u))[l8];
        uint qlw     = ((__global const uint*)(blk + 48u))[l];
        uint v_off   = b * 256u + chunk * 64u + sub;
        float4 vlo   = vload4(0, v + v_off);
        float4 vhi   = vload4(0, v + v_off + 32u);
        float4 wlo   = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
            (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
            (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
            (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
        float4 whi   = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
            (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
            (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
            (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
        float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
        acc          = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc));
        acc          = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc));
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Wave32 expert-indexed `Q6_K` matrix-vector product (2 rows/Wave32, `REQ-008`, `REQ-019`, `OCL-002`,
/// `OCL-005`).
/// @details Computes 2 output rows per Wave32 (`global = (((rows + 1) / 2) * 32, active), local = (32, 1)`),
///          sharing `vload4` activations across both rows with zero LDS and `ds_bpermute` reduction.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights Contiguous 3D `Q6_K` expert weight tensor bytes (`210` B / `256` elems).
/// @param[in] x Input activation buffer (`[active, cols]` indexed by `k / x_group_size`, else `[cols]`).
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_moe_matvec_q6_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r0 = (uint)get_group_id(0) * 2u;
    if (r0 >= rows) {
        return;
    }
    uint r1                        = r0 + 1u;
    bool has_r1                    = (r1 < rows);
    uint k                         = (uint)get_group_id(1);
    uint l                         = (uint)get_local_id(0);
    uint e                         = expert_ids[k];
    uint n                         = l >> 4;
    uint pair                      = (l >> 3) & 1u;
    uint l8                        = l & 7u;
    uint sub                       = l8 * 4u;
    uint is                        = l8 >> 2;
    uint sh_lo                     = pair * 2u;
    uint sh_hi                     = sh_lo + 4u;
    uint sc_base                   = n * 8u + is + pair * 2u;
    uint blocks_per_row            = cols / 256u;
    size_t row_stride              = (size_t)blocks_per_row * 210u;
    __global const uchar* row_ptr0 = weights + (((size_t)e * (size_t)rows + (size_t)r0) * row_stride);
    __global const uchar* row_ptr1 = row_ptr0 + (has_r1 ? row_stride : 0u);
    __global const float* v        = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc0                     = 0.0f;
    float acc1                     = 0.0f;

    for (uint b = 0u; b < blocks_per_row; ++b) {
        uint v_off = b * 256u + n * 128u + pair * 32u + sub;
        float4 vlo = vload4(0, v + v_off);
        float4 vhi = vload4(0, v + v_off + 64u);
        {
            __global const uchar* blk = row_ptr0 + (size_t)b * 210u;
            __global const char* sc   = (__global const char*)(blk + 192u);
            float d                   = vload_half(104, (__global const half*)blk);
            float d_lo                = d * (float)sc[sc_base];
            float d_hi                = d * (float)sc[sc_base + 4u];
            uchar4 ql4                = vload4(0, blk + n * 64u + pair * 32u + sub);
            uchar4 qh4                = vload4(0, blk + 128u + n * 32u + sub);
            float4 wlo                = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
            float4 whi                = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
            acc0                      = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), acc0));
        }
        if (has_r1) {
            __global const uchar* blk = row_ptr1 + (size_t)b * 210u;
            __global const char* sc   = (__global const char*)(blk + 192u);
            float d                   = vload_half(104, (__global const half*)blk);
            float d_lo                = d * (float)sc[sc_base];
            float d_hi                = d * (float)sc[sc_base + 4u];
            uchar4 ql4                = vload4(0, blk + n * 64u + pair * 32u + sub);
            uchar4 qh4                = vload4(0, blk + 128u + n * 32u + sub);
            float4 wlo                = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
                (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
            float4 whi                = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
                (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
            acc1                      = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), acc1));
        }
    }
    acc0 = herald_amd_gfx1200_wave32_sum(acc0);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r0] = acc0;
    }
    if (has_r1) {
        acc1 = herald_amd_gfx1200_wave32_sum(acc1);
        if (l == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)r1] = acc1;
        }
    }
}

/// @brief Wave32 expert-indexed `Q8_0` matrix-vector product (4 blocks/wave, `REQ-008`, `REQ-019`, `OCL-002`,
/// `OCL-005`).
/// @details Uses vectorized `vload4` reads and register-only `ds_bpermute` Wave32 reduction (zero LDS).
///          Launch as `global = (rows * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights Contiguous 3D `Q8_0` expert weight tensor bytes (`34` B / `32` elems).
/// @param[in] x Input activation buffer (`[active, cols]` indexed by `k / x_group_size`, else `[cols]`).
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `32`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_moe_matvec_q8_0(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    uint e                        = expert_ids[k];
    uint blk_lane                 = l >> 3;
    uint sub                      = (l & 7u) * 4u;
    uint blocks_per_row           = cols / 32u;
    __global const uchar* row_ptr = weights + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 34u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc                     = 0.0f;

    for (uint b = blk_lane; b < blocks_per_row; b += 4u) {
        __global const uchar* blk = row_ptr + (size_t)b * 34u;
        float d                   = vload_half(0, (__global const half*)blk);
        char4 q4                  = vload4(0, (__global const char*)(blk + 2u) + sub);
        float4 w4                 = (float4)((float)q4.x, (float)q4.y, (float)q4.z, (float)q4.w);
        float4 v4                 = vload4(0, v + b * 32u + sub);
        acc                       = fma(d, dot(w4, v4), acc);
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Wave32 expert-indexed `IQ4_XS` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-002`, `OCL-005`).
/// @details Maps 8 sub-blocks across 32 lanes (4 lanes per sub-block), caches the 16-entry LUT in LDS,
///          performs coalesced 128-byte nibble loads and `vload4` activation reads, and reduces with
///          register-only `ds_bpermute` Wave32 reduction (no reduction barriers).
///          Launch as `global = (rows * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights Contiguous 3D `IQ4_XS` expert weight tensor bytes (`136` B / `256` elems).
/// @param[in] x Input activation buffer (`[active, cols]` indexed by `k / x_group_size`, else `[cols]`).
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_moe_matvec_iq4_xs(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    uint e                        = expert_ids[k];
    uint ib                       = l >> 2;
    uint sub                      = (l & 3u) * 4u;
    uint blocks_per_row           = cols / 256u;
    __global const uchar* row_ptr = weights + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 136u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    __local float lut[16];
    if (l < 16u) {
        lut[l] = (float)k_iq4_nl_lut[l];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    float acc = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 136u;
        float d                   = vload_half(0, (__global const half*)blk);
        uint sh                   = (uint)blk[2u] | ((uint)blk[3u] << 8);
        uint sl4                  = ((__global const uint*)(blk + 4u))[0];
        uint sl_byte              = (sl4 >> ((ib >> 1) * 8u)) & 0xFFu;
        int ls                    = (int)(((sl_byte >> (4u * (ib & 1u))) & 0x0Fu) | (((sh >> (2u * ib)) & 3u) << 4));
        float dl                  = d * (float)(ls - 32);
        uint q4w                  = ((__global const uint*)(blk + 8u))[l];
        uint v_off                = b * 256u + ib * 32u + sub;
        float4 vlo                = vload4(0, v + v_off);
        float4 vhi                = vload4(0, v + v_off + 16u);
        float4 wlo
            = (float4)(lut[q4w & 0x0Fu], lut[(q4w >> 8) & 0x0Fu], lut[(q4w >> 16) & 0x0Fu], lut[(q4w >> 24) & 0x0Fu]);
        float4 whi = (float4)(lut[(q4w >> 4) & 0x0Fu], lut[(q4w >> 12) & 0x0Fu], lut[(q4w >> 20) & 0x0Fu],
            lut[(q4w >> 28) & 0x0Fu]);
        acc        = fma(dl, dot(wlo, vlo) + dot(whi, vhi), acc);
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Decode two scale and minimum pairs for a Q4_K or Q5_K expert.
/// @details OCL-005-17. GGUF uses the upper two bits of the first eight bytes for groups four to seven.
///          OpenCL C 1.2 section 6.3 defines the operators. Both block strides preserve word alignment.
/// @param[in] header Twelve packed bytes at offset four within the super-block.
/// @param[in] chunk Index from zero to three of the two adjacent groups.
/// @return Two scales followed by their respective minima, each in the range zero to 63.
/// @satisfies OCL-005-17
static inline float4 herald_amd_gfx1200_expert_scales(__global const uchar* header, uint chunk)
{
    __global const uint* words = (__global const uint*)header;
    uint shift                 = (chunk & 1u) * 16u;
    uint pair                  = ((words[0] >> shift) & 0xffffu) | ((words[1] >> shift) << 16u);
    uint tail                  = words[2] >> shift;
    // OCL-005-17. Move the upper nibbles into the minimum bytes. Keep the scale nibbles in place.
    uint low  = (tail & 0x0f0fu) | ((tail & 0xf0f0u) << 12u);
    uint high = (pair >> 2u) & 0x30303030u;
    // Chunks zero and one use the direct fields. The other two use the reconstructed fields.
    uint mask   = 0u - (chunk >> 1u);
    uint packed = bitselect(pair & 0x3f3f3f3fu, low | high, mask);
    return (float4)((float)(packed & 255u), (float)((packed >> 8) & 255u), (float)((packed >> 16) & 255u),
        (float)(packed >> 24));
}

/// @brief Wave32 fused expert-indexed `Q4_K` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-002`, `OCL-005`).
/// @details Reads `vlo`/`vhi` once per super-block and accumulates both gate and up rows before applying
///          `silu(g) * u` on lane 0, eliminating one dispatch and global gate/up materialization.
///          Launch as `global = (rows * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] gate_weights Contiguous 3D `Q4_K` expert gate weights.
/// @param[in] up_weights Contiguous 3D `Q4_K` expert up weights.
/// @param[in] x Shared input activation vector `[cols]` floats.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_moe_fused_swiglu_q4_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k)
{
    uint r                      = (uint)get_group_id(0);
    uint k                      = (uint)get_group_id(1);
    uint l                      = (uint)get_local_id(0);
    uint e                      = expert_ids[k];
    uint chunk                  = l >> 3;
    uint sub                    = (l & 7u) * 4u;
    uint blocks_per_row         = cols / 256u;
    size_t row_off              = ((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 144u;
    __global const uchar* g_ptr = gate_weights + row_off;
    __global const uchar* u_ptr = up_weights + row_off;
    __global const float* x_tok = x + (size_t)(k / top_k) * (size_t)cols;
    float acc_g                 = 0.0f;
    float acc_u                 = 0.0f;

    // OCL-005-04. Overlap independent block loads without reassociating the FP32 accumulators.
    // One group covers the eight super-blocks in a 2048-column row.
#pragma unroll 8
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gblk = g_ptr + (size_t)b * 144u;
        __global const uchar* ublk = u_ptr + (size_t)b * 144u;
        uint v_off                 = b * 256u + chunk * 64u + sub;
        float4 vlo                 = vload4(0, x_tok + v_off);
        float4 vhi                 = vload4(0, x_tok + v_off + 32u);
        float sum_lo               = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi               = vhi.x + vhi.y + vhi.z + vhi.w;
        {
            float gd         = vload_half(0, (__global const half*)gblk);
            float gm         = vload_half(1, (__global const half*)gblk);
            float4 gate_meta = herald_amd_gfx1200_expert_scales(gblk + 4u, chunk);
            uint gq4         = ((__global const uint*)(gblk + 16u))[l];
            float4 gwlo      = (float4)((float)(gq4 & 0x0Fu), (float)((gq4 >> 8) & 0x0Fu), (float)((gq4 >> 16) & 0x0Fu),
                (float)((gq4 >> 24) & 0x0Fu));
            float4 gwhi      = (float4)((float)((gq4 >> 4) & 0x0Fu), (float)((gq4 >> 12) & 0x0Fu),
                (float)((gq4 >> 20) & 0x0Fu), (float)((gq4 >> 28) & 0x0Fu));
            acc_g            = fma(gd * gate_meta.x, dot(gwlo, vlo), fma(-(gm * gate_meta.z), sum_lo, acc_g));
            acc_g            = fma(gd * gate_meta.y, dot(gwhi, vhi), fma(-(gm * gate_meta.w), sum_hi, acc_g));
        }
        {
            float ud       = vload_half(0, (__global const half*)ublk);
            float um       = vload_half(1, (__global const half*)ublk);
            float4 up_meta = herald_amd_gfx1200_expert_scales(ublk + 4u, chunk);
            uint uq4       = ((__global const uint*)(ublk + 16u))[l];
            float4 uwlo    = (float4)((float)(uq4 & 0x0Fu), (float)((uq4 >> 8) & 0x0Fu), (float)((uq4 >> 16) & 0x0Fu),
                (float)((uq4 >> 24) & 0x0Fu));
            float4 uwhi    = (float4)((float)((uq4 >> 4) & 0x0Fu), (float)((uq4 >> 12) & 0x0Fu),
                (float)((uq4 >> 20) & 0x0Fu), (float)((uq4 >> 28) & 0x0Fu));
            acc_u          = fma(ud * up_meta.x, dot(uwlo, vlo), fma(-(um * up_meta.z), sum_lo, acc_u));
            acc_u          = fma(ud * up_meta.y, dot(uwhi, vhi), fma(-(um * up_meta.w), sum_hi, acc_u));
        }
    }
    // OCL-005-11. Only lane zero consumes these two ordered sums.
    acc_g = herald_amd_gfx1200_mix_lane_zero(acc_g);
    acc_u = herald_amd_gfx1200_mix_lane_zero(acc_u);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

/// @brief Reconstruct four unsigned Q5_K expert weights together.
/// @details Preserve the byte order and exact integer values before each dot product (`OCL-005-04`, `OCL-005-06`).
/// @param[in] low Low nibbles aligned to bit zero of each byte.
/// @param[in] high Fifth bits aligned to bit zero of each byte.
/// @return Four FP32 weights in increasing byte order.
/// @satisfies OCL-005-12
static inline float4 herald_amd_gfx1200_expert_bytes(uint low, uint high)
{
    // Mask after shifting so adjacent bytes cannot contribute to a weight.
    uint packed = (low & 0x0F0F0F0Fu) | ((high & 0x01010101u) << 4);
    return (float4)((float)(packed & 255u), (float)((packed >> 8) & 255u), (float)((packed >> 16) & 255u),
        (float)(packed >> 24));
}

/// @brief Wave32 fused expert-indexed `Q5_K` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-002`, `OCL-005`).
/// @details Launch as `global = (rows * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] gate_weights Contiguous 3D `Q5_K` expert gate weights.
/// @param[in] up_weights Contiguous 3D `Q5_K` expert up weights.
/// @param[in] x Shared input activation vector `[cols]` floats.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @satisfies OCL-005-04
__kernel void herald_amd_gfx1200_moe_fused_swiglu_q5_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k)
{
    uint r                      = (uint)get_group_id(0);
    uint k                      = (uint)get_group_id(1);
    uint l                      = (uint)get_local_id(0);
    uint e                      = expert_ids[k];
    uint chunk                  = l >> 3;
    uint l8                     = l & 7u;
    uint sub                    = l8 * 4u;
    uint sh0                    = chunk * 2u;
    uint sh1                    = sh0 + 1u;
    uint blocks_per_row         = cols / 256u;
    size_t row_off              = ((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 176u;
    __global const uchar* g_ptr = gate_weights + row_off;
    __global const uchar* u_ptr = up_weights + row_off;
    __global const float* x_tok = x + (size_t)(k / top_k) * (size_t)cols;
    float acc_g                 = 0.0f;
    float acc_u                 = 0.0f;

    // OCL-005-04. Overlap independent block loads without reassociating the FP32 accumulators.
    // Four blocks limit register pressure from the additional high bits.
#pragma unroll 4
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gblk = g_ptr + (size_t)b * 176u;
        __global const uchar* ublk = u_ptr + (size_t)b * 176u;
        uint v_off                 = b * 256u + chunk * 64u + sub;
        float4 vlo                 = vload4(0, x_tok + v_off);
        float4 vhi                 = vload4(0, x_tok + v_off + 32u);
        float sum_lo               = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi               = vhi.x + vhi.y + vhi.z + vhi.w;
        {
            float gd         = vload_half(0, (__global const half*)gblk);
            float gm         = vload_half(1, (__global const half*)gblk);
            float4 gate_meta = herald_amd_gfx1200_expert_scales(gblk + 4u, chunk);
            uint gqhw        = ((__global const uint*)(gblk + 16u))[l8];
            uint gqlw        = ((__global const uint*)(gblk + 48u))[l];
            float4 gwlo      = herald_amd_gfx1200_expert_bytes(gqlw, gqhw >> sh0);
            float4 gwhi      = herald_amd_gfx1200_expert_bytes(gqlw >> 4, gqhw >> sh1);
            acc_g            = fma(gd * gate_meta.x, dot(gwlo, vlo), fma(-(gm * gate_meta.z), sum_lo, acc_g));
            acc_g            = fma(gd * gate_meta.y, dot(gwhi, vhi), fma(-(gm * gate_meta.w), sum_hi, acc_g));
        }
        {
            float ud       = vload_half(0, (__global const half*)ublk);
            float um       = vload_half(1, (__global const half*)ublk);
            float4 up_meta = herald_amd_gfx1200_expert_scales(ublk + 4u, chunk);
            uint uqhw      = ((__global const uint*)(ublk + 16u))[l8];
            uint uqlw      = ((__global const uint*)(ublk + 48u))[l];
            float4 uwlo    = herald_amd_gfx1200_expert_bytes(uqlw, uqhw >> sh0);
            float4 uwhi    = herald_amd_gfx1200_expert_bytes(uqlw >> 4, uqhw >> sh1);
            acc_u          = fma(ud * up_meta.x, dot(uwlo, vlo), fma(-(um * up_meta.z), sum_lo, acc_u));
            acc_u          = fma(ud * up_meta.y, dot(uwhi, vhi), fma(-(um * up_meta.w), sum_hi, acc_u));
        }
    }
    // OCL-005-11. Only lane zero consumes these two ordered sums.
    acc_g = herald_amd_gfx1200_mix_lane_zero(acc_g);
    acc_u = herald_amd_gfx1200_mix_lane_zero(acc_u);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

/// @brief Decode four IQ4_XS indices from the low nibbles of a packed word.
/// @details RDNA 4 V_PERM_B32 selects bytes 0 to 3 from the second operand and 4 to 7 from the first.
///          Keep byte positions fixed when bit three selects the upper table bank (OCL-005-19).
/// @param[in] indices Four byte positions containing independent four-bit indices.
/// @return Signed table entries in the original dot product order.
/// @satisfies OCL-005-19
static inline float4 herald_amd_gfx1200_expert_iq4_values(uint indices)
{
    uint pick   = indices & 0x07070707u;
    uint lower  = __builtin_amdgcn_perm(as_uint(vload4(1, k_iq4_nl_lut)), as_uint(vload4(0, k_iq4_nl_lut)), pick);
    uint upper  = __builtin_amdgcn_perm(as_uint(vload4(3, k_iq4_nl_lut)), as_uint(vload4(2, k_iq4_nl_lut)), pick);
    uint bank   = 0x03020100u | ((indices >> 1) & 0x04040404u);
    uint packed = __builtin_amdgcn_perm(upper, lower, bank);
    return (float4)((float)(char)(packed & 0xffu), (float)(char)((packed >> 8) & 0xffu),
        (float)(char)((packed >> 16) & 0xffu), (float)(char)(packed >> 24));
}

/// @brief Wave32 fused expert-indexed `IQ4_XS` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-002`, `OCL-005`).
/// @details Launch as `global = (rows * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] gate_weights Contiguous 3D `IQ4_XS` expert gate weights (`136` B / `256` elems).
/// @param[in] up_weights Contiguous 3D `IQ4_XS` expert up weights (`136` B / `256` elems).
/// @param[in] x Shared input activation vector `[cols]` floats.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @satisfies OCL-005-05
/// @satisfies OCL-005-19
__kernel void herald_amd_gfx1200_moe_fused_swiglu_iq4_xs(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k)
{
    uint r                      = (uint)get_group_id(0);
    uint k                      = (uint)get_group_id(1);
    uint l                      = (uint)get_local_id(0);
    uint e                      = expert_ids[k];
    uint ib                     = l >> 2;
    uint sub                    = (l & 3u) * 4u;
    uint blocks_per_row         = cols / 256u;
    size_t row_off              = ((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 136u;
    __global const uchar* g_ptr = gate_weights + row_off;
    __global const uchar* u_ptr = up_weights + row_off;
    __global const float* x_tok = x + (size_t)(k / top_k) * (size_t)cols;
    float acc_g                 = 0.0f;
    float acc_u                 = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gblk = g_ptr + (size_t)b * 136u;
        __global const uchar* ublk = u_ptr + (size_t)b * 136u;
        uint v_off                 = b * 256u + ib * 32u + sub;
        float4 vlo                 = vload4(0, x_tok + v_off);
        float4 vhi                 = vload4(0, x_tok + v_off + 16u);
        {
            float gd    = vload_half(0, (__global const half*)gblk);
            uint gsh    = (uint)gblk[2u] | ((uint)gblk[3u] << 8);
            uint gsl4   = ((__global const uint*)(gblk + 4u))[0];
            uint gsl_b  = (gsl4 >> ((ib >> 1) * 8u)) & 0xFFu;
            int gls     = (int)(((gsl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((gsh >> (2u * ib)) & 3u) << 4));
            float gdl   = gd * (float)(gls - 32);
            uint gq4    = ((__global const uint*)(gblk + 8u))[l];
            float4 gwlo = herald_amd_gfx1200_expert_iq4_values(gq4);
            float4 gwhi = herald_amd_gfx1200_expert_iq4_values(gq4 >> 4);
            acc_g       = fma(gdl, dot(gwlo, vlo) + dot(gwhi, vhi), acc_g);
        }
        {
            float ud    = vload_half(0, (__global const half*)ublk);
            uint ush    = (uint)ublk[2u] | ((uint)ublk[3u] << 8);
            uint usl4   = ((__global const uint*)(ublk + 4u))[0];
            uint usl_b  = (usl4 >> ((ib >> 1) * 8u)) & 0xFFu;
            int uls     = (int)(((usl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((ush >> (2u * ib)) & 3u) << 4));
            float udl   = ud * (float)(uls - 32);
            uint uq4    = ((__global const uint*)(ublk + 8u))[l];
            float4 uwlo = herald_amd_gfx1200_expert_iq4_values(uq4);
            float4 uwhi = herald_amd_gfx1200_expert_iq4_values(uq4 >> 4);
            acc_u       = fma(udl, dot(uwlo, vlo) + dot(uwhi, vhi), acc_u);
        }
    }
    acc_g = herald_amd_gfx1200_mix_lane_zero(acc_g);
    acc_u = herald_amd_gfx1200_mix_lane_zero(acc_u);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

// ============================================================================
// Section 8: RDNA 4 Expert-Grouped MoE 16x16x16 WMMA Prefill GEMM Kernels
// (REQ-008, REQ-019, OCL-002, OCL-005, AMD RDNA4 ISA)

/// @brief Scatters a `16x16` Wave32 WMMA output fragment into canonical MoE slot order (`REQ-008`, `REQ-019`).
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] acc Eight FP32 accumulator lanes for the calling thread.
/// @param[in] slot_ids LDS array mapping tile row `[0, m_count)` to canonical active slot index.
/// @param[in] m_base First tile row index (`0` or `16`).
/// @param[in] m_count Valid token count in the current `M_TILE=32` tile.
/// @param[in] r Weight row index (`n` column) for this lane.
/// @param[in] rows Output row count per expert.
/// @satisfies OCL-005-05
static inline void herald_amd_gfx1200_scatter_wmma_tile(
    __global float* dst, float8 acc, __local const uint* slot_ids, uint m_base, uint m_count, uint r, uint rows)
{
    if (r >= rows) {
        return;
    }
    if (m_base + 0u < m_count) {
        dst[(size_t)slot_ids[m_base + 0u] * (size_t)rows + (size_t)r] = acc.s0;
    }
    if (m_base + 1u < m_count) {
        dst[(size_t)slot_ids[m_base + 1u] * (size_t)rows + (size_t)r] = acc.s1;
    }
    if (m_base + 2u < m_count) {
        dst[(size_t)slot_ids[m_base + 2u] * (size_t)rows + (size_t)r] = acc.s2;
    }
    if (m_base + 3u < m_count) {
        dst[(size_t)slot_ids[m_base + 3u] * (size_t)rows + (size_t)r] = acc.s3;
    }
    if (m_base + 4u < m_count) {
        dst[(size_t)slot_ids[m_base + 4u] * (size_t)rows + (size_t)r] = acc.s4;
    }
    if (m_base + 5u < m_count) {
        dst[(size_t)slot_ids[m_base + 5u] * (size_t)rows + (size_t)r] = acc.s5;
    }
    if (m_base + 6u < m_count) {
        dst[(size_t)slot_ids[m_base + 6u] * (size_t)rows + (size_t)r] = acc.s6;
    }
    if (m_base + 7u < m_count) {
        dst[(size_t)slot_ids[m_base + 7u] * (size_t)rows + (size_t)r] = acc.s7;
    }
}

/// @brief Applies `silu(g) * u` in registers and scatters a `16x16` Wave32 WMMA tile (`REQ-008`, `REQ-019`).
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] g Gate accumulator lanes.
/// @param[in] u Up accumulator lanes.
/// @param[in] slot_ids LDS array mapping tile row `[0, m_count)` to canonical active slot index.
/// @param[in] m_base First tile row index (`0` or `16`).
/// @param[in] m_count Valid token count in the current `M_TILE=32` tile.
/// @param[in] r Weight row index (`n` column) for this lane.
/// @param[in] rows Output row count per expert.
/// @satisfies OCL-005-05
static inline void herald_amd_gfx1200_scatter_wmma_swiglu_tile(
    __global float* dst, float8 g, float8 u, __local const uint* slot_ids, uint m_base, uint m_count, uint r, uint rows)
{
    if (r >= rows) {
        return;
    }
    if (m_base + 0u < m_count) {
        dst[(size_t)slot_ids[m_base + 0u] * (size_t)rows + (size_t)r] = (g.s0 / (1.0f + exp(-g.s0))) * u.s0;
    }
    if (m_base + 1u < m_count) {
        dst[(size_t)slot_ids[m_base + 1u] * (size_t)rows + (size_t)r] = (g.s1 / (1.0f + exp(-g.s1))) * u.s1;
    }
    if (m_base + 2u < m_count) {
        dst[(size_t)slot_ids[m_base + 2u] * (size_t)rows + (size_t)r] = (g.s2 / (1.0f + exp(-g.s2))) * u.s2;
    }
    if (m_base + 3u < m_count) {
        dst[(size_t)slot_ids[m_base + 3u] * (size_t)rows + (size_t)r] = (g.s3 / (1.0f + exp(-g.s3))) * u.s3;
    }
    if (m_base + 4u < m_count) {
        dst[(size_t)slot_ids[m_base + 4u] * (size_t)rows + (size_t)r] = (g.s4 / (1.0f + exp(-g.s4))) * u.s4;
    }
    if (m_base + 5u < m_count) {
        dst[(size_t)slot_ids[m_base + 5u] * (size_t)rows + (size_t)r] = (g.s5 / (1.0f + exp(-g.s5))) * u.s5;
    }
    if (m_base + 6u < m_count) {
        dst[(size_t)slot_ids[m_base + 6u] * (size_t)rows + (size_t)r] = (g.s6 / (1.0f + exp(-g.s6))) * u.s6;
    }
    if (m_base + 7u < m_count) {
        dst[(size_t)slot_ids[m_base + 7u] * (size_t)rows + (size_t)r] = (g.s7 / (1.0f + exp(-g.s7))) * u.s7;
    }
}

/// @brief Gathers a `32x64` FP32 activation tile into `half` LDS `As[32][72]` (`REQ-008`, `REQ-019`).
/// @details Uses 128 threads (`32` tokens x `4` threads/token x `4 x vload4` = 16 floats/thread).
/// @param[out] As LDS activation tile (`stride = 72` halfs for conflict-free `vload8`).
/// @param[in] x Input activation matrix floats.
/// @param[in] x_tok_ids LDS array mapping tile row to input slice index (`slot / group_size`).
/// @param[in] lid Workgroup local ID in `[0, 128)`.
/// @param[in] m_count Valid tokens in this `M_TILE=32` tile.
/// @param[in] cols Inner dimension.
/// @param[in] k_base Starting `K` column for this `BK=64` stage.
/// @satisfies OCL-005-05
static inline void herald_amd_gfx1200_load_grouped_x_tile(__local half As[32][72], __global const float* x,
    __local const uint* x_tok_ids, uint lid, uint m_count, uint cols, uint k_base)
{
    uint at = lid >> 2;
    uint ak = (lid & 3u) * 16u;
    if (at < m_count) {
        __global const float* mp = x + (size_t)x_tok_ids[at] * (size_t)cols + k_base + ak;
#pragma unroll
        for (uint i = 0u; i < 4u; ++i) {
            vstore4(convert_half4(vload4(i, mp)), 0, &As[at][ak + i * 4u]);
        }
    } else {
        half4 z = (half4)(0.0h);
#pragma unroll
        for (uint i = 0u; i < 4u; ++i) {
            vstore4(z, 0, &As[at][ak + i * 4u]);
        }
    }
}

/// @brief Dequantizes one `64x64` `Q4_K` weight stage into `half` LDS `Bs[64][72]` (`REQ-008`, `REQ-019`).
/// @param[out] Bs LDS weight tile (`stride = 72`).
/// @param[in] e_base Base pointer for the active expert's weight matrix.
/// @param[in] wg_r First output row of this workgroup tile.
/// @param[in] rows Output rows per expert.
/// @param[in] bpr Super-blocks per row (`cols / 256`).
/// @param[in] b Super-block index.
/// @param[in] ch Sub-stage index in `[0, 4)` (`BK=64` each).
/// @param[in] lid Workgroup local ID in `[0, 128)`.
/// @satisfies OCL-005-05
static inline void herald_amd_gfx1200_dequant_tile_q4_k(
    __local half Bs[64][72], __global const uchar* e_base, uint wg_r, uint rows, uint bpr, uint b, uint ch, uint lid)
{
    uint lr      = lid >> 1;
    uint bk_half = (lid & 1u) * 16u;
    uint gr      = wg_r + lr;
    if (gr >= rows) {
        half4 z = (half4)(0.0h);
#pragma unroll
        for (uint w = 0u; w < 4u; ++w) {
            vstore4(z, 0, &Bs[lr][bk_half + w * 4u]);
            vstore4(z, 0, &Bs[lr][32u + bk_half + w * 4u]);
        }
        return;
    }
    __global const uchar* blk = e_base + ((size_t)gr * (size_t)bpr + (size_t)b) * 144u;
    float d                   = vload_half(0, (__global const half*)blk);
    float dmin                = vload_half(1, (__global const half*)blk);
    uint sc0 = 0u, m0_u = 0u, sc1 = 0u, m1_u = 0u;
    herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, ch, &sc0, &m0_u, &sc1, &m1_u);
    float d0      = d * (float)sc0;
    float m0      = -(dmin * (float)m0_u);
    float d1      = d * (float)sc1;
    float m1      = -(dmin * (float)m1_u);
    uint4 qv      = vload4(0, (__global const uint*)(blk + 16u + ch * 32u + bk_half));
    uint words[4] = { qv.x, qv.y, qv.z, qv.w };
#pragma unroll
    for (uint w = 0u; w < 4u; ++w) {
        uint wd = words[w];
        vstore4((half4)((half)fma(d0, (float)(wd & 0x0Fu), m0), (half)fma(d0, (float)((wd >> 8) & 0x0Fu), m0),
                    (half)fma(d0, (float)((wd >> 16) & 0x0Fu), m0), (half)fma(d0, (float)((wd >> 24) & 0x0Fu), m0)),
            0, &Bs[lr][bk_half + w * 4u]);
        vstore4((half4)((half)fma(d1, (float)((wd >> 4) & 0x0Fu), m1), (half)fma(d1, (float)((wd >> 12) & 0x0Fu), m1),
                    (half)fma(d1, (float)((wd >> 20) & 0x0Fu), m1), (half)fma(d1, (float)((wd >> 28) & 0x0Fu), m1)),
            0, &Bs[lr][32u + bk_half + w * 4u]);
    }
}

/// @brief Dequantizes one `64x64` `Q5_K` weight stage into `half` LDS `Bs[64][72]` (`REQ-008`, `REQ-019`).
/// @param[out] Bs LDS weight tile (`stride = 72`).
/// @param[in] e_base Base pointer for the active expert's weight matrix.
/// @param[in] wg_r First output row of this workgroup tile.
/// @param[in] rows Output rows per expert.
/// @param[in] bpr Super-blocks per row (`cols / 256`).
/// @param[in] b Super-block index.
/// @param[in] ch Sub-stage index in `[0, 4)` (`BK=64` each).
/// @param[in] lid Workgroup local ID in `[0, 128)`.
/// @satisfies OCL-005-05
static inline void herald_amd_gfx1200_dequant_tile_q5_k(
    __local half Bs[64][72], __global const uchar* e_base, uint wg_r, uint rows, uint bpr, uint b, uint ch, uint lid)
{
    uint lr      = lid >> 1;
    uint bk_half = (lid & 1u) * 16u;
    uint gr      = wg_r + lr;
    if (gr >= rows) {
        half4 z = (half4)(0.0h);
#pragma unroll
        for (uint w = 0u; w < 4u; ++w) {
            vstore4(z, 0, &Bs[lr][bk_half + w * 4u]);
            vstore4(z, 0, &Bs[lr][32u + bk_half + w * 4u]);
        }
        return;
    }
    __global const uchar* blk = e_base + ((size_t)gr * (size_t)bpr + (size_t)b) * 176u;
    float d                   = vload_half(0, (__global const half*)blk);
    float dmin                = vload_half(1, (__global const half*)blk);
    uint sc0 = 0u, m0_u = 0u, sc1 = 0u, m1_u = 0u;
    herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, ch, &sc0, &m0_u, &sc1, &m1_u);
    float d0         = d * (float)sc0;
    float m0         = -(dmin * (float)m0_u);
    float d1         = d * (float)sc1;
    float m1         = -(dmin * (float)m1_u);
    uint4 qh4        = vload4(0, (__global const uint*)(blk + 16u + bk_half));
    uint4 ql4        = vload4(0, (__global const uint*)(blk + 48u + ch * 32u + bk_half));
    uint qh_words[4] = { qh4.x, qh4.y, qh4.z, qh4.w };
    uint ql_words[4] = { ql4.x, ql4.y, ql4.z, ql4.w };
    uint bit0        = ch * 2u;
    uint bit1        = bit0 + 1u;
#pragma unroll
    for (uint w = 0u; w < 4u; ++w) {
        uint wd = ql_words[w];
        uint hd = qh_words[w];
        vstore4((half4)((half)fma(d0, (float)((wd & 0x0Fu) | ((((hd >> 0) >> bit0) & 1u) << 4)), m0),
                    (half)fma(d0, (float)(((wd >> 8) & 0x0Fu) | ((((hd >> 8) >> bit0) & 1u) << 4)), m0),
                    (half)fma(d0, (float)(((wd >> 16) & 0x0Fu) | ((((hd >> 16) >> bit0) & 1u) << 4)), m0),
                    (half)fma(d0, (float)(((wd >> 24) & 0x0Fu) | ((((hd >> 24) >> bit0) & 1u) << 4)), m0)),
            0, &Bs[lr][bk_half + w * 4u]);
        vstore4((half4)((half)fma(d1, (float)(((wd >> 4) & 0x0Fu) | ((((hd >> 0) >> bit1) & 1u) << 4)), m1),
                    (half)fma(d1, (float)(((wd >> 12) & 0x0Fu) | ((((hd >> 8) >> bit1) & 1u) << 4)), m1),
                    (half)fma(d1, (float)(((wd >> 20) & 0x0Fu) | ((((hd >> 16) >> bit1) & 1u) << 4)), m1),
                    (half)fma(d1, (float)(((wd >> 28) & 0x0Fu) | ((((hd >> 24) >> bit1) & 1u) << 4)), m1)),
            0, &Bs[lr][32u + bk_half + w * 4u]);
    }
}

/// @brief Dequantizes one `64x64` `Q6_K` weight stage into `half` LDS `Bs[64][72]` (`REQ-008`, `REQ-019`).
/// @details Uses byte loads for `ql`/`qh` because `Q6_K` super-blocks are 210 bytes (2-byte aligned).
/// @param[out] Bs LDS weight tile (`stride = 72`).
/// @param[in] e_base Base pointer for the active expert's weight matrix.
/// @param[in] wg_r First output row of this workgroup tile.
/// @param[in] rows Output rows per expert.
/// @param[in] bpr Super-blocks per row (`cols / 256`).
/// @param[in] b Super-block index.
/// @param[in] ch Sub-stage index in `[0, 4)` (`BK=64` each).
/// @param[in] lid Workgroup local ID in `[0, 128)`.
/// @satisfies OCL-005-05
static inline void herald_amd_gfx1200_dequant_tile_q6_k(
    __local half Bs[64][72], __global const uchar* e_base, uint wg_r, uint rows, uint bpr, uint b, uint ch, uint lid)
{
    uint lr      = lid >> 1;
    uint sc_sub  = lid & 1u;
    uint bk_half = sc_sub * 16u;
    uint gr      = wg_r + lr;
    if (gr >= rows) {
        half4 z = (half4)(0.0h);
#pragma unroll
        for (uint w = 0u; w < 4u; ++w) {
            vstore4(z, 0, &Bs[lr][bk_half + w * 4u]);
            vstore4(z, 0, &Bs[lr][32u + bk_half + w * 4u]);
        }
        return;
    }
    __global const uchar* blk = e_base + ((size_t)gr * (size_t)bpr + (size_t)b) * 210u;
    float d                   = vload_half(104, (__global const half*)blk);
    __global const uchar* ql  = blk;
    __global const uchar* qh  = blk + 128u;
    __global const char* sc   = (__global const char*)(blk + 192u);
    uint n                    = ch >> 1;
    uint use_hi               = ch & 1u;
    uint q_part0              = use_hi * 2u;
    uint q_part1              = q_part0 + 1u;
    uint qh_sh0               = q_part0 * 2u;
    uint qh_sh1               = q_part1 * 2u;
    float d0                  = d * (float)sc[n * 8u + q_part0 * 2u + sc_sub];
    float d1                  = d * (float)sc[n * 8u + q_part1 * 2u + sc_sub];
#pragma unroll
    for (uint i = 0u; i < 16u; ++i) {
        uchar ql0                 = ql[n * 64u + bk_half + i];
        uchar ql1                 = ql[n * 64u + 32u + bk_half + i];
        uchar qhv                 = qh[n * 32u + bk_half + i];
        uint lo0                  = use_hi ? (ql0 >> 4) : (ql0 & 0x0Fu);
        uint lo1                  = use_hi ? (ql1 >> 4) : (ql1 & 0x0Fu);
        int q6_0                  = (int)(lo0 | (((qhv >> qh_sh0) & 3u) << 4)) - 32;
        int q6_1                  = (int)(lo1 | (((qhv >> qh_sh1) & 3u) << 4)) - 32;
        Bs[lr][bk_half + i]       = (half)(d0 * (float)q6_0);
        Bs[lr][32u + bk_half + i] = (half)(d1 * (float)q6_1);
    }
}

/// @brief Dequantizes one `64x64` `IQ4_XS` weight stage into `half` LDS `Bs[64][72]` (`REQ-008`, `REQ-019`).
/// @param[out] Bs LDS weight tile (`stride = 72`).
/// @param[in] lut LDS 16-entry `IQ4_NL` lookup table.
/// @param[in] e_base Base pointer for the active expert's weight matrix.
/// @param[in] wg_r First output row of this workgroup tile.
/// @param[in] rows Output rows per expert.
/// @param[in] bpr Super-blocks per row (`cols / 256`).
/// @param[in] b Super-block index.
/// @param[in] ch Sub-stage index in `[0, 4)` (`BK=64` = 2 `IQ4_XS` sub-blocks).
/// @param[in] lid Workgroup local ID in `[0, 128)`.
/// @satisfies OCL-005-05
static inline void herald_amd_gfx1200_dequant_tile_iq4_xs(__local half Bs[64][72], __local const float* lut,
    __global const uchar* e_base, uint wg_r, uint rows, uint bpr, uint b, uint ch, uint lid)
{
    uint lr       = lid >> 1;
    uint half_id  = lid & 1u;
    uint gr       = wg_r + lr;
    uint out_base = half_id * 32u;
    if (gr >= rows) {
        half4 z = (half4)(0.0h);
#pragma unroll
        for (uint w = 0u; w < 4u; ++w) {
            vstore4(z, 0, &Bs[lr][out_base + w * 4u]);
            vstore4(z, 0, &Bs[lr][out_base + 16u + w * 4u]);
        }
        return;
    }
    // IQ4_XS block size (136 B) is 4-byte aligned.
    __global const uchar* blk = e_base + ((size_t)gr * (size_t)bpr + (size_t)b) * 136u;
    float d                   = vload_half(0, (__global const half*)blk);
    uint sh                   = (uint)blk[2u] | ((uint)blk[3u] << 8);
    uint sl4                  = ((__global const uint*)(blk + 4u))[0];
    uint ib                   = ch * 2u + half_id;
    uint sl_byte              = (sl4 >> ((ib >> 1) * 8u)) & 0xFFu;
    int ls                    = (int)(((sl_byte >> (4u * (ib & 1u))) & 0x0Fu) | (((sh >> (2u * ib)) & 3u) << 4));
    float dl                  = d * (float)(ls - 32);
    uint4 qv                  = vload4(0, (__global const uint*)(blk + 8u + ib * 16u));
    uint words[4]             = { qv.x, qv.y, qv.z, qv.w };
#pragma unroll
    for (uint w = 0u; w < 4u; ++w) {
        uint wd = words[w];
        vstore4((half4)((half)(dl * lut[wd & 0x0Fu]), (half)(dl * lut[(wd >> 8) & 0x0Fu]),
                    (half)(dl * lut[(wd >> 16) & 0x0Fu]), (half)(dl * lut[(wd >> 24) & 0x0Fu])),
            0, &Bs[lr][out_base + w * 4u]);
        vstore4((half4)((half)(dl * lut[(wd >> 4) & 0x0Fu]), (half)(dl * lut[(wd >> 12) & 0x0Fu]),
                    (half)(dl * lut[(wd >> 20) & 0x0Fu]), (half)(dl * lut[(wd >> 28) & 0x0Fu])),
            0, &Bs[lr][out_base + 16u + w * 4u]);
    }
}

/// @brief Resolves expert matrix base pointer for resident or tiered grouped MoE kernels (`OCL-005-28`).
/// @param[in] w_vram Resident VRAM expert weight buffer.
/// @param[in] w_host Cold pinned-host expert weight buffer (`w_vram` when `tiered_mode == 0`).
/// @param[in] remap Signed expert remap table (`>= 0` VRAM slot, `< 0` host slot `-rm - 1`).
/// @param[in] tiered_mode Non-zero to index through `remap`.
/// @param[in] e Logical expert index.
/// @param[in] exp_bytes Byte size of one expert matrix.
/// @return Global byte pointer to expert `e`'s weight matrix.
/// @satisfies OCL-005-28
static inline __global const uchar* herald_amd_gfx1200_moe_expert_ptr(__global const uchar* w_vram,
    __global const uchar* w_host, __global const int* remap, uint tiered_mode, uint e, size_t exp_bytes)
{
    if (tiered_mode == 0u) {
        return w_vram + (size_t)e * exp_bytes;
    }
    int rm    = remap[e];
    uint slot = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    return ((rm >= 0) ? w_vram : w_host) + (size_t)slot * exp_bytes;
}

/// @brief Expert-grouped RDNA 4 WMMA fused `Q4_K` SwiGLU GEMM (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] gate_weights Contiguous 3D `Q4_K` expert gate weights.
/// @param[in] up_weights Contiguous 3D `Q4_K` expert up weights.
/// @param[in] x Input activation matrix `[batch, cols]` floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] top_k Experts per token.
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-05
__kernel void herald_amd_gfx1200_moe_wmma_swiglu_q4_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r        = (uint)get_group_id(0) * 64u;
    uint lid         = (uint)get_local_id(0);
    uint wid         = lid >> 5;
    uint lane        = lid & 31u;
    uint lane16      = lane & 15u;
    uint hgrp        = lane >> 4;
    uint wt          = wid >> 1;
    uint wr          = wid & 1u;
    uint bpr         = cols / 256u;
    size_t exp_bytes = (size_t)rows * (size_t)bpr * 144u;
    __global const uchar* g_base
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_base
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    __local half As[32][72];
    __local half Bs[64][72];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / top_k;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 g0      = (float8)(0.0f);
        float8 g1      = (float8)(0.0f);
        float8 u0      = (float8)(0.0f);
        float8 u1      = (float8)(0.0f);
        bool active_wt = (wt == 0u) || (m_count > 16u);

        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_q4_k(Bs, g_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        g0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, g0);
                        g1         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, g1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
                herald_amd_gfx1200_dequant_tile_q4_k(Bs, u_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        u0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, u0);
                        u1         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, u1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        if (active_wt) {
            uint m_base = wt * 16u + hgrp * 8u;
            uint r0     = wg_r + wr * 32u + lane16;
            herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g0, u0, slot_ids, m_base, m_count, r0, rows);
            herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g1, u1, slot_ids, m_base, m_count, r0 + 16u, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief Expert-grouped RDNA 4 WMMA fused `Q5_K` SwiGLU GEMM (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] gate_weights Contiguous 3D `Q5_K` expert gate weights.
/// @param[in] up_weights Contiguous 3D `Q5_K` expert up weights.
/// @param[in] x Input activation matrix `[batch, cols]` floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] top_k Experts per token.
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-05
__kernel void herald_amd_gfx1200_moe_wmma_swiglu_q5_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r        = (uint)get_group_id(0) * 64u;
    uint lid         = (uint)get_local_id(0);
    uint wid         = lid >> 5;
    uint lane        = lid & 31u;
    uint lane16      = lane & 15u;
    uint hgrp        = lane >> 4;
    uint wt          = wid >> 1;
    uint wr          = wid & 1u;
    uint bpr         = cols / 256u;
    size_t exp_bytes = (size_t)rows * (size_t)bpr * 176u;
    __global const uchar* g_base
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_base
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    __local half As[32][72];
    __local half Bs[64][72];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / top_k;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 g0      = (float8)(0.0f);
        float8 g1      = (float8)(0.0f);
        float8 u0      = (float8)(0.0f);
        float8 u1      = (float8)(0.0f);
        bool active_wt = (wt == 0u) || (m_count > 16u);

        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_q5_k(Bs, g_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        g0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, g0);
                        g1         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, g1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
                herald_amd_gfx1200_dequant_tile_q5_k(Bs, u_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        u0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, u0);
                        u1         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, u1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        if (active_wt) {
            uint m_base = wt * 16u + hgrp * 8u;
            uint r0     = wg_r + wr * 32u + lane16;
            herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g0, u0, slot_ids, m_base, m_count, r0, rows);
            herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g1, u1, slot_ids, m_base, m_count, r0 + 16u, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief Expert-grouped RDNA 4 WMMA fused `IQ4_XS` SwiGLU GEMM (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] gate_weights Contiguous 3D `IQ4_XS` expert gate weights.
/// @param[in] up_weights Contiguous 3D `IQ4_XS` expert up weights.
/// @param[in] x Input activation matrix `[batch, cols]` floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] top_k Experts per token.
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_moe_wmma_swiglu_iq4_xs(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r        = (uint)get_group_id(0) * 64u;
    uint lid         = (uint)get_local_id(0);
    uint wid         = lid >> 5;
    uint lane        = lid & 31u;
    uint lane16      = lane & 15u;
    uint hgrp        = lane >> 4;
    uint wt          = wid >> 1;
    uint wr          = wid & 1u;
    uint bpr         = cols / 256u;
    size_t exp_bytes = (size_t)rows * (size_t)bpr * 136u;
    __global const uchar* g_base
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_base
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    __local half As[32][72];
    __local half Bs[64][72];
    __local float lut[16];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / top_k;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 g0      = (float8)(0.0f);
        float8 g1      = (float8)(0.0f);
        float8 u0      = (float8)(0.0f);
        float8 u1      = (float8)(0.0f);
        bool active_wt = (wt == 0u) || (m_count > 16u);

        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_iq4_xs(Bs, lut, g_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        g0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, g0);
                        g1         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, g1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
                herald_amd_gfx1200_dequant_tile_iq4_xs(Bs, lut, u_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        u0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, u0);
                        u1         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, u1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        if (active_wt) {
            uint m_base = wt * 16u + hgrp * 8u;
            uint r0     = wg_r + wr * 32u + lane16;
            herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g0, u0, slot_ids, m_base, m_count, r0, rows);
            herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g1, u1, slot_ids, m_base, m_count, r0 + 16u, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief Expert-grouped RDNA 4 WMMA `Q4_K` matrix multiply (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] weights Contiguous 3D `Q4_K` expert weights.
/// @param[in] x Input activation matrix floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Slots sharing one input row (`1` for `ffn_down`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_moe_wmma_q4_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r                    = (uint)get_group_id(0) * 64u;
    uint lid                     = (uint)get_local_id(0);
    uint wid                     = lid >> 5;
    uint lane                    = lid & 31u;
    uint lane16                  = lane & 15u;
    uint hgrp                    = lane >> 4;
    uint wt                      = wid >> 1;
    uint wr                      = wid & 1u;
    uint bpr                     = cols / 256u;
    __global const uchar* e_base = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * (size_t)bpr * 144u);

    __local half As[32][72];
    __local half Bs[64][72];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / x_group_size;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 acc0    = (float8)(0.0f);
        float8 acc1    = (float8)(0.0f);
        bool active_wt = (wt == 0u) || (m_count > 16u);

        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_q4_k(Bs, e_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        acc0       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, acc0);
                        acc1       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, acc1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        if (active_wt) {
            uint m_base = wt * 16u + hgrp * 8u;
            uint r0     = wg_r + wr * 32u + lane16;
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc0, slot_ids, m_base, m_count, r0, rows);
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc1, slot_ids, m_base, m_count, r0 + 16u, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief Expert-grouped RDNA 4 WMMA `Q5_K` matrix multiply (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] weights Contiguous 3D `Q5_K` expert weights.
/// @param[in] x Input activation matrix floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Slots sharing one input row (`1` for `ffn_down`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_moe_wmma_q5_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r                    = (uint)get_group_id(0) * 64u;
    uint lid                     = (uint)get_local_id(0);
    uint wid                     = lid >> 5;
    uint lane                    = lid & 31u;
    uint lane16                  = lane & 15u;
    uint hgrp                    = lane >> 4;
    uint wt                      = wid >> 1;
    uint wr                      = wid & 1u;
    uint bpr                     = cols / 256u;
    __global const uchar* e_base = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * (size_t)bpr * 176u);

    __local half As[32][72];
    __local half Bs[64][72];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / x_group_size;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 acc0    = (float8)(0.0f);
        float8 acc1    = (float8)(0.0f);
        bool active_wt = (wt == 0u) || (m_count > 16u);

        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_q5_k(Bs, e_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        acc0       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, acc0);
                        acc1       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, acc1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        if (active_wt) {
            uint m_base = wt * 16u + hgrp * 8u;
            uint r0     = wg_r + wr * 32u + lane16;
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc0, slot_ids, m_base, m_count, r0, rows);
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc1, slot_ids, m_base, m_count, r0 + 16u, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief Expert-grouped RDNA 4 WMMA `Q6_K` matrix multiply (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] weights Contiguous 3D `Q6_K` expert weights.
/// @param[in] x Input activation matrix floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Slots sharing one input row (`1` for `ffn_down`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_moe_wmma_q6_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r                    = (uint)get_group_id(0) * 64u;
    uint lid                     = (uint)get_local_id(0);
    uint wid                     = lid >> 5;
    uint lane                    = lid & 31u;
    uint lane16                  = lane & 15u;
    uint hgrp                    = lane >> 4;
    uint wt                      = wid >> 1;
    uint wr                      = wid & 1u;
    uint bpr                     = cols / 256u;
    __global const uchar* e_base = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * (size_t)bpr * 210u);

    __local half As[32][72];
    __local half Bs[64][72];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / x_group_size;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 acc0    = (float8)(0.0f);
        float8 acc1    = (float8)(0.0f);
        bool active_wt = (wt == 0u) || (m_count > 16u);

        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_q6_k(Bs, e_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        acc0       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, acc0);
                        acc1       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, acc1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        if (active_wt) {
            uint m_base = wt * 16u + hgrp * 8u;
            uint r0     = wg_r + wr * 32u + lane16;
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc0, slot_ids, m_base, m_count, r0, rows);
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc1, slot_ids, m_base, m_count, r0 + 16u, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief Expert-grouped RDNA 4 WMMA `IQ4_XS` matrix multiply (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] weights Contiguous 3D `IQ4_XS` expert weights.
/// @param[in] x Input activation matrix floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Slots sharing one input row (`1` for `ffn_down`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_moe_wmma_iq4_xs(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r                    = (uint)get_group_id(0) * 64u;
    uint lid                     = (uint)get_local_id(0);
    uint wid                     = lid >> 5;
    uint lane                    = lid & 31u;
    uint lane16                  = lane & 15u;
    uint hgrp                    = lane >> 4;
    uint wt                      = wid >> 1;
    uint wr                      = wid & 1u;
    uint bpr                     = cols / 256u;
    __global const uchar* e_base = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * (size_t)bpr * 136u);

    __local half As[32][72];
    __local half Bs[64][72];
    __local float lut[16];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / x_group_size;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 acc0    = (float8)(0.0f);
        float8 acc1    = (float8)(0.0f);
        bool active_wt = (wt == 0u) || (m_count > 16u);

        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_iq4_xs(Bs, lut, e_base, wg_r, rows, bpr, b, ch, lid);
                barrier(CLK_LOCAL_MEM_FENCE);
                if (active_wt) {
#pragma unroll
                    for (uint kk = 0u; kk < 64u; kk += 16u) {
                        uint k_off = kk + hgrp * 8u;
                        half8 a    = vload8(0, &As[wt * 16u + lane16][k_off]);
                        half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                        half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                        acc0       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b0, acc0);
                        acc1       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, b1, acc1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        if (active_wt) {
            uint m_base = wt * 16u + hgrp * 8u;
            uint r0     = wg_r + wr * 32u + lane16;
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc0, slot_ids, m_base, m_count, r0, rows);
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc1, slot_ids, m_base, m_count, r0 + 16u, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

// ============================================================================
// Section 9: Chunkwise WY Gated DeltaNet (BC=16) & Tiled FlashAttention-2 (headDim=256) WMMA Kernels

/// @brief Chunkwise parallel WY Gated DeltaNet prefill (`BC = 16`) using RDNA 4 WMMA (`REQ-008`, `REQ-009`, `REQ-019`,
/// `OCL-005`).
/// @details Ported from `mqServe`'s `lin_delta_chunk16` using multiplicative decay prefix products
///          (zero `log`/`exp`, exact for `decay == 0`) and AMD RDNA 4 `v_wmma_f32_16x16x16_f16`.
///          Two workgroups cooperate independently per value head, each owning 64 columns of the
///          `128x128` recurrent state matrix resident in per-wave FP32 registers (`float8 S_reg[8]`).
///          Launch as `global = num_heads * 2 * 128, local = 128` with `head_dim == 128`.
/// @param[out] out Output tensor `[batch, num_heads, 128]` floats.
/// @param[in,out] state Recurrent state tensor `[num_heads, 128, 128]` floats.
/// @param[in] q Query tensor `[batch, num_heads, 128]` floats.
/// @param[in] k Key tensor `[batch, num_heads, 128]` floats.
/// @param[in] v Value tensor `[batch, num_heads, 128]` floats.
/// @param[in] decay Multiplicative decay scalars `[batch, num_heads]` floats.
/// @param[in] beta Delta-rule step scalars `[batch, num_heads]` floats.
/// @param[in] num_heads Number of value/state heads.
/// @param[in] head_dim Square state dimension per head (must be `128`).
/// @param[in] batch Number of prompt tokens (`>= 1`).
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_gated_deltanet_wy_chunk16(__global float* out, __global float* state,
    __global const float* q, __global const float* k, __global const float* v, __global const float* decay,
    __global const float* beta, uint num_heads, uint head_dim, uint batch)
{
    uint gid = (uint)get_group_id(0);
    uint h   = gid >> 1;
    if (h >= num_heads || head_dim != 128u) {
        return;
    }
    uint vt        = gid & 1u;
    uint v0        = vt * 64u;
    uint lid       = (uint)get_local_id(0);
    uint w         = lid >> 5;
    uint lane      = lid & 31u;
    uint lane16    = lane & 15u;
    uint hgrp      = lane >> 4;
    uint vec_total = num_heads * 128u;
    size_t s_base  = (size_t)h * (size_t)(128u * 128u);

    __local half K_s[16][128];
    __local half Kt_s[128][16];
    __local half WQ_s[16][128];
    __local half Vt_s[64][16];
    __local float T_f[16][16];
    __local float ratio[16][16];
    __local half T_h[16][16];
    __local half TW_h[16][16];
    __local float g_s[16];
    __local float beta_s[16];
    __local float p_pref[16];
    __local float p_suff[16];

    // Load this workgroup's [128 k][64 v] state slice once into wave-local FP32 registers.
    uint v_col = v0 + w * 16u + lane16;
    float8 S_reg[8];
#pragma unroll
    for (uint kb = 0u; kb < 8u; ++kb) {
        uint r_base = kb * 16u + hgrp * 8u;
        S_reg[kb]   = (float8)(state[s_base + (size_t)(r_base + 0u) * 128u + v_col],
            state[s_base + (size_t)(r_base + 1u) * 128u + v_col], state[s_base + (size_t)(r_base + 2u) * 128u + v_col],
            state[s_base + (size_t)(r_base + 3u) * 128u + v_col], state[s_base + (size_t)(r_base + 4u) * 128u + v_col],
            state[s_base + (size_t)(r_base + 5u) * 128u + v_col], state[s_base + (size_t)(r_base + 6u) * 128u + v_col],
            state[s_base + (size_t)(r_base + 7u) * 128u + v_col]);
    }

    for (uint c0 = 0u; c0 < batch; c0 += 16u) {
        uint rem = min(16u, batch - c0);

        // 0. Load decay/beta, K into K_s and Kt_s, and V transposed into Vt_s.
        if (lid < 16u) {
            if (lid < rem) {
                size_t h_idx = (size_t)(c0 + lid) * (size_t)num_heads + (size_t)h;
                g_s[lid]     = decay[h_idx];
                beta_s[lid]  = beta[h_idx];
            } else {
                g_s[lid]    = 1.0f;
                beta_s[lid] = 0.0f;
            }
        }
#pragma unroll
        for (uint idx = lid; idx < 16u * 128u; idx += 128u) {
            uint t  = idx >> 7;
            uint d  = idx & 127u;
            half kh = 0.0h;
            if (t < rem) {
                size_t vb = (size_t)(c0 + t) * (size_t)vec_total + (size_t)(h * 128u);
                kh        = (half)k[vb + d];
            }
            K_s[t][d]  = kh;
            Kt_s[d][t] = kh;
        }
#pragma unroll
        for (uint idx = lid; idx < 16u * 64u; idx += 128u) {
            uint t   = idx >> 6;
            uint col = idx & 63u;
            half vh  = 0.0h;
            if (t < rem) {
                size_t vb = (size_t)(c0 + t) * (size_t)vec_total + (size_t)(h * 128u) + v0;
                vh        = (half)v[vb + col];
            }
            Vt_s[col][t] = vh;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // Multiplicative decay prefix/suffix products and strictly causal ratio table (safe for g == 0).
        if (lid < 16u) {
            uint r   = lid;
            float pf = 1.0f;
            for (uint j = 0u; j <= r; ++j) {
                pf *= g_s[j];
            }
            p_pref[r] = pf;
            float ps  = 1.0f;
            for (uint j = r + 1u; j < 16u; ++j) {
                ps *= g_s[j];
            }
            p_suff[r] = ps;
            for (uint c = 0u; c < 16u; ++c) {
                float rt = 0.0f;
                if (c == r) {
                    rt = 1.0f;
                } else if (c < r) {
                    rt = 1.0f;
                    for (uint j = c + 1u; j <= r; ++j) {
                        rt *= g_s[j];
                    }
                }
                ratio[r][c] = rt;
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 1. Wave 0 computes A_raw = K * K^T (16x16) via 8 RDNA 4 WMMA steps.
        if (w == 0u) {
            float8 a_acc = (float8)(0.0f);
#pragma unroll
            for (uint kb = 0u; kb < 8u; ++kb) {
                uint k_off = kb * 16u + hgrp * 8u;
                half8 ka   = vload8(0, &K_s[lane16][k_off]);
                half8 kb_v = vload8(0, &K_s[lane16][k_off]);
                a_acc      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(ka, kb_v, a_acc);
            }
            uint r_base              = hgrp * 8u;
            T_f[r_base + 0u][lane16] = a_acc.s0;
            T_f[r_base + 1u][lane16] = a_acc.s1;
            T_f[r_base + 2u][lane16] = a_acc.s2;
            T_f[r_base + 3u][lane16] = a_acc.s3;
            T_f[r_base + 4u][lane16] = a_acc.s4;
            T_f[r_base + 5u][lane16] = a_acc.s5;
            T_f[r_base + 6u][lane16] = a_acc.s6;
            T_f[r_base + 7u][lane16] = a_acc.s7;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

#pragma unroll
        for (uint pass = 0u; pass < 2u; ++pass) {
            uint idx  = lid + pass * 128u;
            uint r    = idx >> 4;
            uint c    = idx & 15u;
            T_f[r][c] = (c < r) ? (beta_s[r] * ratio[r][c] * T_f[r][c]) : 0.0f;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 2. Forward-substitute T = (I + A)^{-1}, emitting T_U = T diag(beta) and -T_W = -T diag(beta * p_pref).
        if (lid < 16u) {
            uint c = lid;
            float tcol[16];
#pragma unroll
            for (uint r = 0u; r < 16u; ++r) {
                tcol[r] = 0.0f;
            }
            tcol[c] = 1.0f;
            for (uint r = c + 1u; r < 16u; ++r) {
                float sum = 0.0f;
                for (uint u = c; u < r; ++u) {
                    sum = fma(T_f[r][u], tcol[u], sum);
                }
                tcol[r] = -sum;
            }
            float bc = beta_s[c];
            float wc = -bc * p_pref[c];
#pragma unroll
            for (uint r = 0u; r < 16u; ++r) {
                T_h[r][c]  = (half)(tcol[r] * bc);
                TW_h[r][c] = (half)(tcol[r] * wc);
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 3. U = T_U * V directly into per-wave FP32 accumulator d_acc.
        float8 d_acc = (float8)(0.0f);
        {
            uint c_off = hgrp * 8u;
            half8 ta   = vload8(0, &T_h[lane16][c_off]);
            half8 vb   = vload8(0, &Vt_s[w * 16u + lane16][c_off]);
            d_acc      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(ta, vb, d_acc);
        }

        // 4. W_neg = (-T_W) * K (16x128) into WQ_s: 4 waves split 128 cols (2 tiles each).
        {
            uint c_off = hgrp * 8u;
            half8 twa  = vload8(0, &TW_h[lane16][c_off]);
#pragma unroll
            for (uint jb = 0u; jb < 2u; ++jb) {
                uint kb                  = w * 2u + jb;
                half8 kb_v               = vload8(0, &Kt_s[kb * 16u + lane16][c_off]);
                float8 w_acc             = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(twa, kb_v, (float8)(0.0f));
                uint d_col               = kb * 16u + lane16;
                uint r_base              = hgrp * 8u;
                WQ_s[r_base + 0u][d_col] = (half)w_acc.s0;
                WQ_s[r_base + 1u][d_col] = (half)w_acc.s1;
                WQ_s[r_base + 2u][d_col] = (half)w_acc.s2;
                WQ_s[r_base + 3u][d_col] = (half)w_acc.s3;
                WQ_s[r_base + 4u][d_col] = (half)w_acc.s4;
                WQ_s[r_base + 5u][d_col] = (half)w_acc.s5;
                WQ_s[r_base + 6u][d_col] = (half)w_acc.s6;
                WQ_s[r_base + 7u][d_col] = (half)w_acc.s7;
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 5. D = U + W_neg * S (in-register across kb = 0..7).
#pragma unroll
        for (uint kb = 0u; kb < 8u; ++kb) {
            uint k_off = kb * 16u + hgrp * 8u;
            half8 wa   = vload8(0, &WQ_s[lane16][k_off]);
            d_acc      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(wa, convert_half8(S_reg[kb]), d_acc);
        }
        // Reuse Vt_s to stage D^T [64 v][16 t] for Steps 8 and 9.
        {
            uint col               = w * 16u + lane16;
            uint r_base            = hgrp * 8u;
            Vt_s[col][r_base + 0u] = (half)d_acc.s0;
            Vt_s[col][r_base + 1u] = (half)d_acc.s1;
            Vt_s[col][r_base + 2u] = (half)d_acc.s2;
            Vt_s[col][r_base + 3u] = (half)d_acc.s3;
            Vt_s[col][r_base + 4u] = (half)d_acc.s4;
            Vt_s[col][r_base + 5u] = (half)d_acc.s5;
            Vt_s[col][r_base + 6u] = (half)d_acc.s6;
            Vt_s[col][r_base + 7u] = (half)d_acc.s7;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 6. Load Q[16][128] into WQ_s.
#pragma unroll
        for (uint idx = lid; idx < 16u * 128u; idx += 128u) {
            uint t  = idx >> 7;
            uint d  = idx & 127u;
            half qh = 0.0h;
            if (t < rem) {
                size_t vb = (size_t)(c0 + t) * (size_t)vec_total + (size_t)(h * 128u);
                qh        = (half)q[vb + d];
            }
            WQ_s[t][d] = qh;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 7. Wave 0 computes M_raw = Q * K^T (16x16).
        if (w == 0u) {
            float8 m_acc = (float8)(0.0f);
#pragma unroll
            for (uint kb = 0u; kb < 8u; ++kb) {
                uint k_off = kb * 16u + hgrp * 8u;
                half8 qa   = vload8(0, &WQ_s[lane16][k_off]);
                half8 kb_v = vload8(0, &K_s[lane16][k_off]);
                m_acc      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(qa, kb_v, m_acc);
            }
            uint r_base              = hgrp * 8u;
            T_f[r_base + 0u][lane16] = m_acc.s0;
            T_f[r_base + 1u][lane16] = m_acc.s1;
            T_f[r_base + 2u][lane16] = m_acc.s2;
            T_f[r_base + 3u][lane16] = m_acc.s3;
            T_f[r_base + 4u][lane16] = m_acc.s4;
            T_f[r_base + 5u][lane16] = m_acc.s5;
            T_f[r_base + 6u][lane16] = m_acc.s6;
            T_f[r_base + 7u][lane16] = m_acc.s7;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

#pragma unroll
        for (uint pass = 0u; pass < 2u; ++pass) {
            uint idx  = lid + pass * 128u;
            uint r    = idx >> 4;
            uint c    = idx & 15u;
            T_h[r][c] = (c <= r) ? (half)(ratio[r][c] * T_f[r][c]) : 0.0h;
        }
#pragma unroll
        for (uint idx = lid; idx < 16u * 128u; idx += 128u) {
            uint t     = idx >> 7;
            uint d     = idx & 127u;
            WQ_s[t][d] = (half)((float)WQ_s[t][d] * p_pref[t]);
            Kt_s[d][t] = (half)((float)Kt_s[d][t] * p_suff[t]);
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 8. O = M * D + (diag(p_pref) Q) * S -> direct global store.
        float8 o_acc = (float8)(0.0f);
        {
            uint c_off = hgrp * 8u;
            half8 ma   = vload8(0, &T_h[lane16][c_off]);
            half8 db   = vload8(0, &Vt_s[w * 16u + lane16][c_off]);
            o_acc      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(ma, db, o_acc);
        }
#pragma unroll
        for (uint kb = 0u; kb < 8u; ++kb) {
            uint k_off = kb * 16u + hgrp * 8u;
            half8 qa   = vload8(0, &WQ_s[lane16][k_off]);
            o_acc      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(qa, convert_half8(S_reg[kb]), o_acc);
        }
        {
            uint t_base = c0 + hgrp * 8u;
            if (t_base + 0u < batch) {
                out[(size_t)(t_base + 0u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s0;
            }
            if (t_base + 1u < batch) {
                out[(size_t)(t_base + 1u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s1;
            }
            if (t_base + 2u < batch) {
                out[(size_t)(t_base + 2u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s2;
            }
            if (t_base + 3u < batch) {
                out[(size_t)(t_base + 3u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s3;
            }
            if (t_base + 4u < batch) {
                out[(size_t)(t_base + 4u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s4;
            }
            if (t_base + 5u < batch) {
                out[(size_t)(t_base + 5u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s5;
            }
            if (t_base + 6u < batch) {
                out[(size_t)(t_base + 6u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s6;
            }
            if (t_base + 7u < batch) {
                out[(size_t)(t_base + 7u) * (size_t)vec_total + (size_t)(h * 128u) + v_col] = o_acc.s7;
            }
        }

        // 9. Update state in registers: S <- p_pref[15] * S + K_tilde^T * D.
        float8 p_end = (float8)(p_pref[15]);
        half8 db_u   = vload8(0, &Vt_s[w * 16u + lane16][hgrp * 8u]);
#pragma unroll
        for (uint kb = 0u; kb < 8u; ++kb) {
            half8 kt  = vload8(0, &Kt_s[kb * 16u + lane16][hgrp * 8u]);
            S_reg[kb] = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(kt, db_u, S_reg[kb] * p_end);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    // Store final state slice back once.
#pragma unroll
    for (uint kb = 0u; kb < 8u; ++kb) {
        uint r_base                                          = kb * 16u + hgrp * 8u;
        state[s_base + (size_t)(r_base + 0u) * 128u + v_col] = S_reg[kb].s0;
        state[s_base + (size_t)(r_base + 1u) * 128u + v_col] = S_reg[kb].s1;
        state[s_base + (size_t)(r_base + 2u) * 128u + v_col] = S_reg[kb].s2;
        state[s_base + (size_t)(r_base + 3u) * 128u + v_col] = S_reg[kb].s3;
        state[s_base + (size_t)(r_base + 4u) * 128u + v_col] = S_reg[kb].s4;
        state[s_base + (size_t)(r_base + 5u) * 128u + v_col] = S_reg[kb].s5;
        state[s_base + (size_t)(r_base + 6u) * 128u + v_col] = S_reg[kb].s6;
        state[s_base + (size_t)(r_base + 7u) * 128u + v_col] = S_reg[kb].s7;
    }
}

/// @brief Tiled FlashAttention-2 prefill (`BQ = 32, BK = 16`, `head_dim = 256`) using RDNA 4 WMMA (`REQ-008`,
/// `REQ-009`, `REQ-019`, `OCL-005`).
/// @details Launch as 2D NDRange `global = (num_q_heads * 128, (batch + 31) / 32), local = (128, 1)`
///          with `head_dim == 256`. Four Wave32s share one `BQ = 32` query tile and split the `256` head
///          dimensions (`64` each). Supports `F32`, `F16`, `Q8_0`, and `Q4_0` KV caches.
/// @param[out] out Output tensor `[batch, num_q_heads, 256]` floats.
/// @param[in] q Query tensor `[batch, num_q_heads, 256]` floats.
/// @param[in] k_cache Byte-addressed key cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] v_cache Byte-addressed value cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] head_dim Head width (must be `256`).
/// @param[in] pos_start Starting sequence position for batch token `0`.
/// @param[in] scale Attention scaling factor (`1 / sqrt(256)`).
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @param[in] batch Total query token count in the prefill chunk.
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_gqa_flash_wmma_256(__global float* out, __global const float* q,
    __global const uchar* k_cache, __global const uchar* v_cache, uint num_q_heads, uint num_kv_heads, uint head_dim,
    uint pos_start, float scale, uint kv_type, uint batch)
{
    uint qh         = (uint)get_group_id(0);
    uint q_tile     = (uint)get_group_id(1);
    uint q_base_tok = q_tile * 32u;
    if (qh >= num_q_heads || q_base_tok >= batch || head_dim != 256u) {
        return;
    }
    uint lid            = (uint)get_local_id(0);
    uint w              = lid >> 5;
    uint lane           = lid & 31u;
    uint lane16         = lane & 15u;
    uint hgrp           = lane >> 4;
    uint group_size     = num_q_heads / num_kv_heads;
    uint kvh            = qh / group_size;
    size_t row_bytes    = herald_kv_bytes(kv_type, (size_t)num_kv_heads * 256u);
    size_t head_bytes   = herald_kv_bytes(kv_type, 256u);
    size_t kvh_byte_off = (size_t)kvh * head_bytes;
    uint q_rows         = min(32u, batch - q_base_tok);
    uint kv_limit       = pos_start + q_base_tok + q_rows;

    __local half Q_s[32][256];
    __local half KV_s[4096];
    __local float S_part[4][32][16];
    __local half P_s[32][16];
    __local float row_m[32];
    __local float row_l[32];
    __local float row_rescale[32];

    if (lid < 32u) {
        row_m[lid]       = -FLT_MAX;
        row_l[lid]       = 0.0f;
        row_rescale[lid] = 1.0f;
    }

    // Load BQ=32 query tile [32][256] once as FP16.
    __global const float4* q4 = (__global const float4*)q;
#pragma unroll
    for (uint idx = lid; idx < 32u * 64u; idx += 128u) {
        uint r    = idx >> 6;
        uint d4   = idx & 63u;
        half4 qh4 = (half4)(0.0h);
        if (r < q_rows) {
            size_t q4_off = ((size_t)(q_base_tok + r) * (size_t)num_q_heads + (size_t)qh) * 64u + d4;
            qh4           = convert_half4(q4[q4_off]);
        }
        vstore4(qh4, 0, &Q_s[r][d4 * 4u]);
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    float8 o_acc[2][4];
#pragma unroll
    for (uint qb = 0u; qb < 2u; ++qb) {
#pragma unroll
        for (uint dt = 0u; dt < 4u; ++dt) {
            o_acc[qb][dt] = (float8)(0.0f);
        }
    }

    for (uint t_base = 0u; t_base < kv_limit; t_base += 16u) {
        uint k_count = min(16u, kv_limit - t_base);

        // 1. Cooperative dequant load of K[t_base..+16] into KV_s[16][256].
#pragma unroll
        for (uint idx = lid; idx < 16u * 64u; idx += 128u) {
            uint t_loc = idx >> 6;
            uint d4    = idx & 63u;
            half4 kh4  = (half4)(0.0h);
            if (t_loc < k_count) {
                size_t head_off = (size_t)(t_base + t_loc) * row_bytes + kvh_byte_off;
                kh4             = convert_half4(herald_kv_load4_256(k_cache, head_off, d4, kv_type));
            }
            vstore4(kh4, 0, &KV_s[t_loc * 256u + d4 * 4u]);
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 2. Each wave computes its 64-dim partial contribution to S = Q * K^T [32][16].
#pragma unroll
        for (uint qb = 0u; qb < 2u; ++qb) {
            float8 s_acc = (float8)(0.0f);
#pragma unroll
            for (uint dt = 0u; dt < 4u; ++dt) {
                uint d_off = w * 64u + dt * 16u + hgrp * 8u;
                half8 qa   = vload8(0, &Q_s[qb * 16u + lane16][d_off]);
                half8 kb_v = vload8(0, &KV_s[lane16 * 256u + d_off]);
                s_acc      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(qa, kb_v, s_acc);
            }
            uint r_base                    = qb * 16u + hgrp * 8u;
            S_part[w][r_base + 0u][lane16] = s_acc.s0;
            S_part[w][r_base + 1u][lane16] = s_acc.s1;
            S_part[w][r_base + 2u][lane16] = s_acc.s2;
            S_part[w][r_base + 3u][lane16] = s_acc.s3;
            S_part[w][r_base + 4u][lane16] = s_acc.s4;
            S_part[w][r_base + 5u][lane16] = s_acc.s5;
            S_part[w][r_base + 6u][lane16] = s_acc.s6;
            S_part[w][r_base + 7u][lane16] = s_acc.s7;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 3. Reduce S_part[0..3], apply causal mask & online softmax, and load V transposed into KV_s[256][16].
        if (lid < 32u) {
            uint r     = lid;
            uint q_abs = pos_start + q_base_tok + r;
            float sc[16];
            float tile_max = -FLT_MAX;
#pragma unroll
            for (uint c = 0u; c < 16u; ++c) {
                uint k_abs = t_base + c;
                if (r < q_rows && c < k_count && k_abs <= q_abs) {
                    float s_sum = (S_part[0][r][c] + S_part[1][r][c]) + (S_part[2][r][c] + S_part[3][r][c]);
                    float v     = s_sum * scale;
                    sc[c]       = v;
                    tile_max    = fmax(tile_max, v);
                } else {
                    sc[c] = -FLT_MAX;
                }
            }
            float m_old = row_m[r];
            float m_new = fmax(m_old, tile_max);
            float alpha = (m_old > -FLT_MAX * 0.5f && m_new > -FLT_MAX * 0.5f) ? exp(m_old - m_new) : 0.0f;
            float l_sum = 0.0f;
#pragma unroll
            for (uint c = 0u; c < 16u; ++c) {
                float p   = (sc[c] > -FLT_MAX * 0.5f) ? exp(sc[c] - m_new) : 0.0f;
                P_s[r][c] = (half)p;
                l_sum += p;
            }
            row_rescale[r] = alpha;
            row_m[r]       = m_new;
            row_l[r]       = fma(row_l[r], alpha, l_sum);
        }
#pragma unroll
        for (uint idx = lid; idx < 16u * 64u; idx += 128u) {
            uint t_loc = idx >> 6;
            uint d4    = idx & 63u;
            half4 vh4  = (half4)(0.0h);
            if (t_loc < k_count) {
                size_t head_off = (size_t)(t_base + t_loc) * row_bytes + kvh_byte_off;
                vh4             = convert_half4(herald_kv_load4_256(v_cache, head_off, d4, kv_type));
            }
            uint d_base                       = d4 * 4u;
            KV_s[(d_base + 0u) * 16u + t_loc] = vh4.x;
            KV_s[(d_base + 1u) * 16u + t_loc] = vh4.y;
            KV_s[(d_base + 2u) * 16u + t_loc] = vh4.z;
            KV_s[(d_base + 3u) * 16u + t_loc] = vh4.w;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // 4. Rescale running O accumulators and accumulate P_s * V [32][64] per wave.
#pragma unroll
        for (uint qb = 0u; qb < 2u; ++qb) {
            uint r_base    = qb * 16u + hgrp * 8u;
            float8 alpha_v = (float8)(row_rescale[r_base + 0u], row_rescale[r_base + 1u], row_rescale[r_base + 2u],
                row_rescale[r_base + 3u], row_rescale[r_base + 4u], row_rescale[r_base + 5u], row_rescale[r_base + 6u],
                row_rescale[r_base + 7u]);
            half8 pa       = vload8(0, &P_s[qb * 16u + lane16][hgrp * 8u]);
#pragma unroll
            for (uint dt = 0u; dt < 4u; ++dt) {
                uint d_col    = w * 64u + dt * 16u + lane16;
                half8 vb      = vload8(0, &KV_s[d_col * 16u + hgrp * 8u]);
                o_acc[qb][dt] = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(pa, vb, o_acc[qb][dt] * alpha_v);
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    // Epilogue: normalize by row_l and write directly to global out.
#pragma unroll
    for (uint qb = 0u; qb < 2u; ++qb) {
        uint r_base  = qb * 16u + hgrp * 8u;
        float8 inv_l = (float8)((row_l[r_base + 0u] > 0.0f) ? (1.0f / row_l[r_base + 0u]) : 0.0f,
            (row_l[r_base + 1u] > 0.0f) ? (1.0f / row_l[r_base + 1u]) : 0.0f,
            (row_l[r_base + 2u] > 0.0f) ? (1.0f / row_l[r_base + 2u]) : 0.0f,
            (row_l[r_base + 3u] > 0.0f) ? (1.0f / row_l[r_base + 3u]) : 0.0f,
            (row_l[r_base + 4u] > 0.0f) ? (1.0f / row_l[r_base + 4u]) : 0.0f,
            (row_l[r_base + 5u] > 0.0f) ? (1.0f / row_l[r_base + 5u]) : 0.0f,
            (row_l[r_base + 6u] > 0.0f) ? (1.0f / row_l[r_base + 6u]) : 0.0f,
            (row_l[r_base + 7u] > 0.0f) ? (1.0f / row_l[r_base + 7u]) : 0.0f);
#pragma unroll
        for (uint dt = 0u; dt < 4u; ++dt) {
            float8 ov  = o_acc[qb][dt] * inv_l;
            uint d_col = w * 64u + dt * 16u + lane16;
            if (r_base + 0u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 0u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s0;
            }
            if (r_base + 1u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 1u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s1;
            }
            if (r_base + 2u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 2u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s2;
            }
            if (r_base + 3u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 3u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s3;
            }
            if (r_base + 4u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 4u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s4;
            }
            if (r_base + 5u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 5u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s5;
            }
            if (r_base + 6u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 6u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s6;
            }
            if (r_base + 7u < q_rows) {
                out[((size_t)(q_base_tok + r_base + 7u) * (size_t)num_q_heads + (size_t)qh) * 256u + d_col] = ov.s7;
            }
        }
    }
}

/// @brief Half-warp (4 rows/Wave32) small-K `Q5_K` MoE GEMV specialised for `cols == 512` (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details Each 16-lane half-wave computes 2 adjacent rows with coalesced `q_idx = half_q * 4u + l4`,
///          sharing input vectors across the two outputs. Only the first lane consumes each sum (`OCL-005-24`).
///          Launch as `global = (((rows + 3) / 4) * 32, active), local = (32, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights Contiguous 3D `Q5_K` expert weight tensor bytes (`176` B / `256` elems).
/// @param[in] x Input activation buffer (`[active, 512]` indexed by `k / x_group_size`).
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (must be `512`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-06
/// @satisfies OCL-005-24
__kernel void herald_amd_gfx1200_moe_matvec_q5_k_smallk(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint l   = (uint)get_local_id(0);
    uint hw  = l >> 4;
    uint l16 = l & 15u;
    uint r0  = ((uint)get_group_id(0) * 2u + hw) * 2u;
    if (r0 >= rows) {
        return;
    }
    uint r1                        = r0 + 1u;
    bool has_r1                    = (r1 < rows);
    uint k                         = (uint)get_group_id(1);
    uint e                         = expert_ids[k];
    uint chunk                     = l16 >> 2;
    uint l4                        = l16 & 3u;
    uint sh0                       = chunk * 2u;
    uint sh1                       = sh0 + 1u;
    size_t row_stride              = 2u * 176u;
    __global const uchar* row_ptr0 = weights + (((size_t)e * (size_t)rows + (size_t)r0) * row_stride);
    __global const uchar* row_ptr1 = row_ptr0 + (has_r1 ? row_stride : 0u);
    __global const float* v        = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc0                     = 0.0f;
    float acc1                     = 0.0f;

#pragma unroll
    for (uint b = 0u; b < 2u; ++b) {
        __global const uchar* blk0 = row_ptr0 + (size_t)b * 176u;
        float d0                   = vload_half(0, (__global const half*)blk0);
        float m0_s                 = vload_half(1, (__global const half*)blk0);
        float4 meta_a              = herald_amd_gfx1200_expert_scales(blk0 + 4u, chunk);

        float d1                   = 0.0f;
        float m1_s                 = 0.0f;
        float4 meta_b              = (float4)(0.0f);
        __global const uchar* blk1 = row_ptr1 + (size_t)b * 176u;
        if (has_r1) {
            d1     = vload_half(0, (__global const half*)blk1);
            m1_s   = vload_half(1, (__global const half*)blk1);
            meta_b = herald_amd_gfx1200_expert_scales(blk1 + 4u, chunk);
        }
#pragma unroll
        for (uint half_q = 0u; half_q < 2u; ++half_q) {
            uint q_idx   = half_q * 4u + l4;
            uint v_off   = b * 256u + chunk * 64u + q_idx * 4u;
            float4 vlo   = vload4(0, v + v_off);
            float4 vhi   = vload4(0, v + v_off + 32u);
            float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
            float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
            {
                uint qhw   = ((__global const uint*)(blk0 + 16u))[q_idx];
                uint qlw   = ((__global const uint*)(blk0 + 48u))[chunk * 8u + q_idx];
                float4 wlo = herald_amd_gfx1200_expert_bytes(qlw, qhw >> sh0);
                float4 whi = herald_amd_gfx1200_expert_bytes(qlw >> 4, qhw >> sh1);
                acc0       = fma(d0 * meta_a.x, dot(wlo, vlo), fma(-(m0_s * meta_a.z), sum_lo, acc0));
                acc0       = fma(d0 * meta_a.y, dot(whi, vhi), fma(-(m0_s * meta_a.w), sum_hi, acc0));
            }
            if (has_r1) {
                uint qhw   = ((__global const uint*)(blk1 + 16u))[q_idx];
                uint qlw   = ((__global const uint*)(blk1 + 48u))[chunk * 8u + q_idx];
                float4 wlo = herald_amd_gfx1200_expert_bytes(qlw, qhw >> sh0);
                float4 whi = herald_amd_gfx1200_expert_bytes(qlw >> 4, qhw >> sh1);
                acc1       = fma(d1 * meta_b.x, dot(wlo, vlo), fma(-(m1_s * meta_b.z), sum_lo, acc1));
                acc1       = fma(d1 * meta_b.y, dot(whi, vhi), fma(-(m1_s * meta_b.w), sum_hi, acc1));
            }
        }
    }
    acc0 = herald_amd_gfx1200_row_lane_zero(acc0);
    if (l16 == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r0] = acc0;
    }
    if (has_r1) {
        acc1 = herald_amd_gfx1200_row_lane_zero(acc1);
        if (l16 == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)r1] = acc1;
        }
    }
}

/// @brief 4-wave CSR expert-deduplicated small-batch `Q4_K` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Uses multi-row 4-wave workgroups to amortize empty-expert scheduling and keep `x` L1-resident
///          across rows, with a minimal-VGPR `cnt == 1` fast path and scalar register accumulators.
///          Launch as `global = (row_groups * 128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats in canonical slot order.
/// @param[in] gate_weights Contiguous 3D `Q4_K` expert gate weights.
/// @param[in] up_weights Contiguous 3D `Q4_K` expert up weights.
/// @param[in] x Input activation matrix `[batch, cols]` floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uints.
/// @param[in] sorted_slots CSR active slot indices `[active]` uints.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-06
__kernel void herald_amd_gfx1200_moe_dedup_swiglu_q4_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid            = (uint)get_local_id(0);
    uint wid            = lid >> 5;
    uint l              = lid & 31u;
    uint num_r_groups   = (uint)get_num_groups(0);
    uint r_per_wg       = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start        = (uint)get_group_id(0) * r_per_wg;
    uint r_end          = min(rows, r_start + r_per_wg);
    uint chunk          = l >> 3;
    uint sub            = (l & 7u) * 4u;
    uint blocks_per_row = cols / 256u;
    size_t row_stride   = (size_t)blocks_per_row * 144u;
    size_t exp_bytes    = (size_t)rows * row_stride;
    __global const uchar* g_exp
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_exp
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        __global const float* x0 = x + (size_t)(s0 / top_k) * (size_t)cols;
        if (cnt == 1u) {
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* g_ptr = g_exp + (size_t)r * row_stride;
                __global const uchar* u_ptr = u_exp + (size_t)r * row_stride;
                float ag0                   = 0.0f;
                float au0                   = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* gblk = g_ptr + (size_t)b * 144u;
                    __global const uchar* ublk = u_ptr + (size_t)b * 144u;
                    float gd                   = vload_half(0, (__global const half*)gblk);
                    float gm                   = vload_half(1, (__global const half*)gblk);
                    float ud                   = vload_half(0, (__global const half*)ublk);
                    float um                   = vload_half(1, (__global const half*)ublk);
                    uint gsc0 = 0u, gm0 = 0u, gsc1 = 0u, gm1 = 0u;
                    uint usc0 = 0u, um0 = 0u, usc1 = 0u, um1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(gblk + 4u, chunk, &gsc0, &gm0, &gsc1, &gm1);
                    herald_amd_gfx1200_unpack_k4_chunk(ublk + 4u, chunk, &usc0, &um0, &usc1, &um1);
                    uint gq4     = ((__global const uint*)(gblk + 16u))[l];
                    uint uq4     = ((__global const uint*)(ublk + 16u))[l];
                    float4 gwlo  = (float4)((float)(gq4 & 0x0Fu), (float)((gq4 >> 8) & 0x0Fu),
                        (float)((gq4 >> 16) & 0x0Fu), (float)((gq4 >> 24) & 0x0Fu));
                    float4 gwhi  = (float4)((float)((gq4 >> 4) & 0x0Fu), (float)((gq4 >> 12) & 0x0Fu),
                        (float)((gq4 >> 20) & 0x0Fu), (float)((gq4 >> 28) & 0x0Fu));
                    float4 uwlo  = (float4)((float)(uq4 & 0x0Fu), (float)((uq4 >> 8) & 0x0Fu),
                        (float)((uq4 >> 16) & 0x0Fu), (float)((uq4 >> 24) & 0x0Fu));
                    float4 uwhi  = (float4)((float)((uq4 >> 4) & 0x0Fu), (float)((uq4 >> 12) & 0x0Fu),
                        (float)((uq4 >> 20) & 0x0Fu), (float)((uq4 >> 28) & 0x0Fu));
                    uint v_off   = b * 256u + chunk * 64u + sub;
                    float4 vlo   = vload4(0, x0 + v_off);
                    float4 vhi   = vload4(0, x0 + v_off + 32u);
                    float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    ag0          = fma(gd * (float)gsc0, dot(gwlo, vlo), fma(-(gm * (float)gm0), sum_lo, ag0));
                    ag0          = fma(gd * (float)gsc1, dot(gwhi, vhi), fma(-(gm * (float)gm1), sum_hi, ag0));
                    au0          = fma(ud * (float)usc0, dot(uwlo, vlo), fma(-(um * (float)um0), sum_lo, au0));
                    au0          = fma(ud * (float)usc1, dot(uwhi, vhi), fma(-(um * (float)um1), sum_hi, au0));
                }
                float g = herald_amd_gfx1200_wave32_sum(ag0);
                float u = herald_amd_gfx1200_wave32_sum(au0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
            }
        } else {
            uint s1                  = sorted_slots[p + 1u];
            uint s2                  = (cnt >= 3u) ? sorted_slots[p + 2u] : 0u;
            uint s3                  = (cnt == 4u) ? sorted_slots[p + 3u] : 0u;
            __global const float* x1 = x + (size_t)(s1 / top_k) * (size_t)cols;
            __global const float* x2 = (cnt >= 3u) ? (x + (size_t)(s2 / top_k) * (size_t)cols) : x0;
            __global const float* x3 = (cnt == 4u) ? (x + (size_t)(s3 / top_k) * (size_t)cols) : x0;
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* g_ptr = g_exp + (size_t)r * row_stride;
                __global const uchar* u_ptr = u_exp + (size_t)r * row_stride;
                float ag0 = 0.0f, ag1 = 0.0f, ag2 = 0.0f, ag3 = 0.0f;
                float au0 = 0.0f, au1 = 0.0f, au2 = 0.0f, au3 = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* gblk = g_ptr + (size_t)b * 144u;
                    __global const uchar* ublk = u_ptr + (size_t)b * 144u;
                    float gd                   = vload_half(0, (__global const half*)gblk);
                    float gm                   = vload_half(1, (__global const half*)gblk);
                    float ud                   = vload_half(0, (__global const half*)ublk);
                    float um                   = vload_half(1, (__global const half*)ublk);
                    uint gsc0 = 0u, gm0 = 0u, gsc1 = 0u, gm1 = 0u;
                    uint usc0 = 0u, um0 = 0u, usc1 = 0u, um1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(gblk + 4u, chunk, &gsc0, &gm0, &gsc1, &gm1);
                    herald_amd_gfx1200_unpack_k4_chunk(ublk + 4u, chunk, &usc0, &um0, &usc1, &um1);
                    uint gq4    = ((__global const uint*)(gblk + 16u))[l];
                    uint uq4    = ((__global const uint*)(ublk + 16u))[l];
                    float4 gwlo = (float4)((float)(gq4 & 0x0Fu), (float)((gq4 >> 8) & 0x0Fu),
                        (float)((gq4 >> 16) & 0x0Fu), (float)((gq4 >> 24) & 0x0Fu));
                    float4 gwhi = (float4)((float)((gq4 >> 4) & 0x0Fu), (float)((gq4 >> 12) & 0x0Fu),
                        (float)((gq4 >> 20) & 0x0Fu), (float)((gq4 >> 28) & 0x0Fu));
                    float4 uwlo = (float4)((float)(uq4 & 0x0Fu), (float)((uq4 >> 8) & 0x0Fu),
                        (float)((uq4 >> 16) & 0x0Fu), (float)((uq4 >> 24) & 0x0Fu));
                    float4 uwhi = (float4)((float)((uq4 >> 4) & 0x0Fu), (float)((uq4 >> 12) & 0x0Fu),
                        (float)((uq4 >> 20) & 0x0Fu), (float)((uq4 >> 28) & 0x0Fu));
                    float gd0 = gd * (float)gsc0, gm0f = -(gm * (float)gm0);
                    float gd1 = gd * (float)gsc1, gm1f = -(gm * (float)gm1);
                    float ud0 = ud * (float)usc0, um0f = -(um * (float)um0);
                    float ud1 = ud * (float)usc1, um1f = -(um * (float)um1);
                    uint v_off = b * 256u + chunk * 64u + sub;

                    float4 vlo   = vload4(0, x0 + v_off);
                    float4 vhi   = vload4(0, x0 + v_off + 32u);
                    float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    ag0          = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag0));
                    ag0          = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag0));
                    au0          = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au0));
                    au0          = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au0));

                    vlo    = vload4(0, x1 + v_off);
                    vhi    = vload4(0, x1 + v_off + 32u);
                    sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    ag1    = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag1));
                    ag1    = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag1));
                    au1    = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au1));
                    au1    = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au1));

                    if (cnt >= 3u) {
                        vlo    = vload4(0, x2 + v_off);
                        vhi    = vload4(0, x2 + v_off + 32u);
                        sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                        sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                        ag2    = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag2));
                        ag2    = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag2));
                        au2    = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au2));
                        au2    = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au2));
                    }
                    if (cnt == 4u) {
                        vlo    = vload4(0, x3 + v_off);
                        vhi    = vload4(0, x3 + v_off + 32u);
                        sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                        sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                        ag3    = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag3));
                        ag3    = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag3));
                        au3    = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au3));
                        au3    = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au3));
                    }
                }
                float g = herald_amd_gfx1200_wave32_sum(ag0);
                float u = herald_amd_gfx1200_wave32_sum(au0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
                g = herald_amd_gfx1200_wave32_sum(ag1);
                u = herald_amd_gfx1200_wave32_sum(au1);
                if (l == 0u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
                if (cnt >= 3u) {
                    g = herald_amd_gfx1200_wave32_sum(ag2);
                    u = herald_amd_gfx1200_wave32_sum(au2);
                    if (l == 0u) {
                        dst[(size_t)s2 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                    }
                }
                if (cnt == 4u) {
                    g = herald_amd_gfx1200_wave32_sum(ag3);
                    u = herald_amd_gfx1200_wave32_sum(au3);
                    if (l == 0u) {
                        dst[(size_t)s3 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                    }
                }
            }
        }
    }
}

/// @brief 4-wave CSR expert-deduplicated small-batch `Q5_K` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Uses multi-row 4-wave workgroups with a minimal-VGPR `cnt == 1` fast path and scalar accumulators.
///          Launch as `global = (row_groups * 128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats in canonical slot order.
/// @param[in] gate_weights Contiguous 3D `Q5_K` expert gate weights.
/// @param[in] up_weights Contiguous 3D `Q5_K` expert up weights.
/// @param[in] x Input activation matrix `[batch, cols]` floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uints.
/// @param[in] sorted_slots CSR active slot indices `[active]` uints.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_moe_dedup_swiglu_q5_k(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid            = (uint)get_local_id(0);
    uint wid            = lid >> 5;
    uint l              = lid & 31u;
    uint num_r_groups   = (uint)get_num_groups(0);
    uint r_per_wg       = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start        = (uint)get_group_id(0) * r_per_wg;
    uint r_end          = min(rows, r_start + r_per_wg);
    uint chunk          = l >> 3;
    uint l8             = l & 7u;
    uint sub            = l8 * 4u;
    uint sh0            = chunk * 2u;
    uint sh1            = sh0 + 1u;
    uint blocks_per_row = cols / 256u;
    size_t row_stride   = (size_t)blocks_per_row * 176u;
    size_t exp_bytes    = (size_t)rows * row_stride;
    __global const uchar* g_exp
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_exp
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        __global const float* x0 = x + (size_t)(s0 / top_k) * (size_t)cols;
        if (cnt == 1u) {
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* g_ptr = g_exp + (size_t)r * row_stride;
                __global const uchar* u_ptr = u_exp + (size_t)r * row_stride;
                float ag0                   = 0.0f;
                float au0                   = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* gblk = g_ptr + (size_t)b * 176u;
                    __global const uchar* ublk = u_ptr + (size_t)b * 176u;
                    float gd                   = vload_half(0, (__global const half*)gblk);
                    float gm                   = vload_half(1, (__global const half*)gblk);
                    float ud                   = vload_half(0, (__global const half*)ublk);
                    float um                   = vload_half(1, (__global const half*)ublk);
                    uint gsc0 = 0u, gm0 = 0u, gsc1 = 0u, gm1 = 0u;
                    uint usc0 = 0u, um0 = 0u, usc1 = 0u, um1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(gblk + 4u, chunk, &gsc0, &gm0, &gsc1, &gm1);
                    herald_amd_gfx1200_unpack_k4_chunk(ublk + 4u, chunk, &usc0, &um0, &usc1, &um1);
                    uint gqh     = ((__global const uint*)(gblk + 16u))[l8];
                    uint gql     = ((__global const uint*)(gblk + 48u))[l];
                    uint uqh     = ((__global const uint*)(ublk + 16u))[l8];
                    uint uql     = ((__global const uint*)(ublk + 48u))[l];
                    float4 gwlo  = (float4)((float)((gql & 0x0Fu) | (((gqh >> sh0) & 1u) << 4)),
                        (float)(((gql >> 8) & 0x0Fu) | (((gqh >> (8u + sh0)) & 1u) << 4)),
                        (float)(((gql >> 16) & 0x0Fu) | (((gqh >> (16u + sh0)) & 1u) << 4)),
                        (float)(((gql >> 24) & 0x0Fu) | (((gqh >> (24u + sh0)) & 1u) << 4)));
                    float4 gwhi  = (float4)((float)(((gql >> 4) & 0x0Fu) | (((gqh >> sh1) & 1u) << 4)),
                        (float)(((gql >> 12) & 0x0Fu) | (((gqh >> (8u + sh1)) & 1u) << 4)),
                        (float)(((gql >> 20) & 0x0Fu) | (((gqh >> (16u + sh1)) & 1u) << 4)),
                        (float)(((gql >> 28) & 0x0Fu) | (((gqh >> (24u + sh1)) & 1u) << 4)));
                    float4 uwlo  = (float4)((float)((uql & 0x0Fu) | (((uqh >> sh0) & 1u) << 4)),
                        (float)(((uql >> 8) & 0x0Fu) | (((uqh >> (8u + sh0)) & 1u) << 4)),
                        (float)(((uql >> 16) & 0x0Fu) | (((uqh >> (16u + sh0)) & 1u) << 4)),
                        (float)(((uql >> 24) & 0x0Fu) | (((uqh >> (24u + sh0)) & 1u) << 4)));
                    float4 uwhi  = (float4)((float)(((uql >> 4) & 0x0Fu) | (((uqh >> sh1) & 1u) << 4)),
                        (float)(((uql >> 12) & 0x0Fu) | (((uqh >> (8u + sh1)) & 1u) << 4)),
                        (float)(((uql >> 20) & 0x0Fu) | (((uqh >> (16u + sh1)) & 1u) << 4)),
                        (float)(((uql >> 28) & 0x0Fu) | (((uqh >> (24u + sh1)) & 1u) << 4)));
                    uint v_off   = b * 256u + chunk * 64u + sub;
                    float4 vlo   = vload4(0, x0 + v_off);
                    float4 vhi   = vload4(0, x0 + v_off + 32u);
                    float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    ag0          = fma(gd * (float)gsc0, dot(gwlo, vlo), fma(-(gm * (float)gm0), sum_lo, ag0));
                    ag0          = fma(gd * (float)gsc1, dot(gwhi, vhi), fma(-(gm * (float)gm1), sum_hi, ag0));
                    au0          = fma(ud * (float)usc0, dot(uwlo, vlo), fma(-(um * (float)um0), sum_lo, au0));
                    au0          = fma(ud * (float)usc1, dot(uwhi, vhi), fma(-(um * (float)um1), sum_hi, au0));
                }
                float g = herald_amd_gfx1200_wave32_sum(ag0);
                float u = herald_amd_gfx1200_wave32_sum(au0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
            }
        } else {
            uint s1                  = sorted_slots[p + 1u];
            uint s2                  = (cnt >= 3u) ? sorted_slots[p + 2u] : 0u;
            uint s3                  = (cnt == 4u) ? sorted_slots[p + 3u] : 0u;
            __global const float* x1 = x + (size_t)(s1 / top_k) * (size_t)cols;
            __global const float* x2 = (cnt >= 3u) ? (x + (size_t)(s2 / top_k) * (size_t)cols) : x0;
            __global const float* x3 = (cnt == 4u) ? (x + (size_t)(s3 / top_k) * (size_t)cols) : x0;
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* g_ptr = g_exp + (size_t)r * row_stride;
                __global const uchar* u_ptr = u_exp + (size_t)r * row_stride;
                float ag0 = 0.0f, ag1 = 0.0f, ag2 = 0.0f, ag3 = 0.0f;
                float au0 = 0.0f, au1 = 0.0f, au2 = 0.0f, au3 = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* gblk = g_ptr + (size_t)b * 176u;
                    __global const uchar* ublk = u_ptr + (size_t)b * 176u;
                    float gd                   = vload_half(0, (__global const half*)gblk);
                    float gm                   = vload_half(1, (__global const half*)gblk);
                    float ud                   = vload_half(0, (__global const half*)ublk);
                    float um                   = vload_half(1, (__global const half*)ublk);
                    uint gsc0 = 0u, gm0 = 0u, gsc1 = 0u, gm1 = 0u;
                    uint usc0 = 0u, um0 = 0u, usc1 = 0u, um1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(gblk + 4u, chunk, &gsc0, &gm0, &gsc1, &gm1);
                    herald_amd_gfx1200_unpack_k4_chunk(ublk + 4u, chunk, &usc0, &um0, &usc1, &um1);
                    uint gqh    = ((__global const uint*)(gblk + 16u))[l8];
                    uint gql    = ((__global const uint*)(gblk + 48u))[l];
                    uint uqh    = ((__global const uint*)(ublk + 16u))[l8];
                    uint uql    = ((__global const uint*)(ublk + 48u))[l];
                    float4 gwlo = (float4)((float)((gql & 0x0Fu) | (((gqh >> sh0) & 1u) << 4)),
                        (float)(((gql >> 8) & 0x0Fu) | (((gqh >> (8u + sh0)) & 1u) << 4)),
                        (float)(((gql >> 16) & 0x0Fu) | (((gqh >> (16u + sh0)) & 1u) << 4)),
                        (float)(((gql >> 24) & 0x0Fu) | (((gqh >> (24u + sh0)) & 1u) << 4)));
                    float4 gwhi = (float4)((float)(((gql >> 4) & 0x0Fu) | (((gqh >> sh1) & 1u) << 4)),
                        (float)(((gql >> 12) & 0x0Fu) | (((gqh >> (8u + sh1)) & 1u) << 4)),
                        (float)(((gql >> 20) & 0x0Fu) | (((gqh >> (16u + sh1)) & 1u) << 4)),
                        (float)(((gql >> 28) & 0x0Fu) | (((gqh >> (24u + sh1)) & 1u) << 4)));
                    float4 uwlo = (float4)((float)((uql & 0x0Fu) | (((uqh >> sh0) & 1u) << 4)),
                        (float)(((uql >> 8) & 0x0Fu) | (((uqh >> (8u + sh0)) & 1u) << 4)),
                        (float)(((uql >> 16) & 0x0Fu) | (((uqh >> (16u + sh0)) & 1u) << 4)),
                        (float)(((uql >> 24) & 0x0Fu) | (((uqh >> (24u + sh0)) & 1u) << 4)));
                    float4 uwhi = (float4)((float)(((uql >> 4) & 0x0Fu) | (((uqh >> sh1) & 1u) << 4)),
                        (float)(((uql >> 12) & 0x0Fu) | (((uqh >> (8u + sh1)) & 1u) << 4)),
                        (float)(((uql >> 20) & 0x0Fu) | (((uqh >> (16u + sh1)) & 1u) << 4)),
                        (float)(((uql >> 28) & 0x0Fu) | (((uqh >> (24u + sh1)) & 1u) << 4)));
                    float gd0 = gd * (float)gsc0, gm0f = -(gm * (float)gm0);
                    float gd1 = gd * (float)gsc1, gm1f = -(gm * (float)gm1);
                    float ud0 = ud * (float)usc0, um0f = -(um * (float)um0);
                    float ud1 = ud * (float)usc1, um1f = -(um * (float)um1);
                    uint v_off = b * 256u + chunk * 64u + sub;

                    float4 vlo   = vload4(0, x0 + v_off);
                    float4 vhi   = vload4(0, x0 + v_off + 32u);
                    float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    ag0          = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag0));
                    ag0          = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag0));
                    au0          = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au0));
                    au0          = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au0));

                    vlo    = vload4(0, x1 + v_off);
                    vhi    = vload4(0, x1 + v_off + 32u);
                    sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    ag1    = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag1));
                    ag1    = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag1));
                    au1    = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au1));
                    au1    = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au1));

                    if (cnt >= 3u) {
                        vlo    = vload4(0, x2 + v_off);
                        vhi    = vload4(0, x2 + v_off + 32u);
                        sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                        sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                        ag2    = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag2));
                        ag2    = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag2));
                        au2    = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au2));
                        au2    = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au2));
                    }
                    if (cnt == 4u) {
                        vlo    = vload4(0, x3 + v_off);
                        vhi    = vload4(0, x3 + v_off + 32u);
                        sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                        sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                        ag3    = fma(gd0, dot(gwlo, vlo), fma(gm0f, sum_lo, ag3));
                        ag3    = fma(gd1, dot(gwhi, vhi), fma(gm1f, sum_hi, ag3));
                        au3    = fma(ud0, dot(uwlo, vlo), fma(um0f, sum_lo, au3));
                        au3    = fma(ud1, dot(uwhi, vhi), fma(um1f, sum_hi, au3));
                    }
                }
                float g = herald_amd_gfx1200_wave32_sum(ag0);
                float u = herald_amd_gfx1200_wave32_sum(au0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
                g = herald_amd_gfx1200_wave32_sum(ag1);
                u = herald_amd_gfx1200_wave32_sum(au1);
                if (l == 0u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
                if (cnt >= 3u) {
                    g = herald_amd_gfx1200_wave32_sum(ag2);
                    u = herald_amd_gfx1200_wave32_sum(au2);
                    if (l == 0u) {
                        dst[(size_t)s2 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                    }
                }
                if (cnt == 4u) {
                    g = herald_amd_gfx1200_wave32_sum(ag3);
                    u = herald_amd_gfx1200_wave32_sum(au3);
                    if (l == 0u) {
                        dst[(size_t)s3 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                    }
                }
            }
        }
    }
}

/// @brief 4-wave CSR expert-deduplicated small-batch `IQ4_XS` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Uses multi-row 4-wave workgroups with a minimal-VGPR `cnt == 1` fast path and scalar accumulators.
///          Launch as `global = (row_groups * 128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats in canonical slot order.
/// @param[in] gate_weights Contiguous 3D `IQ4_XS` expert gate weights.
/// @param[in] up_weights Contiguous 3D `IQ4_XS` expert up weights.
/// @param[in] x Input activation matrix `[batch, cols]` floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uints.
/// @param[in] sorted_slots CSR active slot indices `[active]` uints.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_moe_dedup_swiglu_iq4_xs(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid = (uint)get_local_id(0);
    __local float lut[16];
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    uint wid            = lid >> 5;
    uint l              = lid & 31u;
    uint num_r_groups   = (uint)get_num_groups(0);
    uint r_per_wg       = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start        = (uint)get_group_id(0) * r_per_wg;
    uint r_end          = min(rows, r_start + r_per_wg);
    uint ib             = l >> 2;
    uint sub            = (l & 3u) * 4u;
    uint blocks_per_row = cols / 256u;
    size_t row_stride   = (size_t)blocks_per_row * 136u;
    size_t exp_bytes    = (size_t)rows * row_stride;
    __global const uchar* g_exp
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_exp
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        __global const float* x0 = x + (size_t)(s0 / top_k) * (size_t)cols;
        if (cnt == 1u) {
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* g_ptr = g_exp + (size_t)r * row_stride;
                __global const uchar* u_ptr = u_exp + (size_t)r * row_stride;
                float ag0                   = 0.0f;
                float au0                   = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* gblk = g_ptr + (size_t)b * 136u;
                    __global const uchar* ublk = u_ptr + (size_t)b * 136u;
                    float gd                   = vload_half(0, (__global const half*)gblk);
                    float ud                   = vload_half(0, (__global const half*)ublk);
                    uint gsh                   = (uint)gblk[2u] | ((uint)gblk[3u] << 8);
                    uint ush                   = (uint)ublk[2u] | ((uint)ublk[3u] << 8);
                    uint gsl4                  = ((__global const uint*)(gblk + 4u))[0];
                    uint usl4                  = ((__global const uint*)(ublk + 4u))[0];
                    uint gsl_b                 = (gsl4 >> ((ib >> 1) * 8u)) & 0xFFu;
                    uint usl_b                 = (usl4 >> ((ib >> 1) * 8u)) & 0xFFu;
                    float gdl                  = gd
                        * (float)((int)(((gsl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((gsh >> (2u * ib)) & 3u) << 4)) - 32);
                    float udl = ud
                        * (float)((int)(((usl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((ush >> (2u * ib)) & 3u) << 4)) - 32);
                    uint gq4    = ((__global const uint*)(gblk + 8u))[l];
                    uint uq4    = ((__global const uint*)(ublk + 8u))[l];
                    float4 gwlo = (float4)(lut[gq4 & 0x0Fu], lut[(gq4 >> 8) & 0x0Fu], lut[(gq4 >> 16) & 0x0Fu],
                        lut[(gq4 >> 24) & 0x0Fu]);
                    float4 gwhi = (float4)(lut[(gq4 >> 4) & 0x0Fu], lut[(gq4 >> 12) & 0x0Fu], lut[(gq4 >> 20) & 0x0Fu],
                        lut[(gq4 >> 28) & 0x0Fu]);
                    float4 uwlo = (float4)(lut[uq4 & 0x0Fu], lut[(uq4 >> 8) & 0x0Fu], lut[(uq4 >> 16) & 0x0Fu],
                        lut[(uq4 >> 24) & 0x0Fu]);
                    float4 uwhi = (float4)(lut[(uq4 >> 4) & 0x0Fu], lut[(uq4 >> 12) & 0x0Fu], lut[(uq4 >> 20) & 0x0Fu],
                        lut[(uq4 >> 28) & 0x0Fu]);
                    uint v_off  = b * 256u + ib * 32u + sub;
                    float4 vlo  = vload4(0, x0 + v_off);
                    float4 vhi  = vload4(0, x0 + v_off + 16u);
                    ag0         = fma(gdl, dot(gwlo, vlo) + dot(gwhi, vhi), ag0);
                    au0         = fma(udl, dot(uwlo, vlo) + dot(uwhi, vhi), au0);
                }
                float g = herald_amd_gfx1200_wave32_sum(ag0);
                float u = herald_amd_gfx1200_wave32_sum(au0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
            }
        } else {
            uint s1                  = sorted_slots[p + 1u];
            uint s2                  = (cnt >= 3u) ? sorted_slots[p + 2u] : 0u;
            uint s3                  = (cnt == 4u) ? sorted_slots[p + 3u] : 0u;
            __global const float* x1 = x + (size_t)(s1 / top_k) * (size_t)cols;
            __global const float* x2 = (cnt >= 3u) ? (x + (size_t)(s2 / top_k) * (size_t)cols) : x0;
            __global const float* x3 = (cnt == 4u) ? (x + (size_t)(s3 / top_k) * (size_t)cols) : x0;
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* g_ptr = g_exp + (size_t)r * row_stride;
                __global const uchar* u_ptr = u_exp + (size_t)r * row_stride;
                float ag0 = 0.0f, ag1 = 0.0f, ag2 = 0.0f, ag3 = 0.0f;
                float au0 = 0.0f, au1 = 0.0f, au2 = 0.0f, au3 = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* gblk = g_ptr + (size_t)b * 136u;
                    __global const uchar* ublk = u_ptr + (size_t)b * 136u;
                    float gd                   = vload_half(0, (__global const half*)gblk);
                    float ud                   = vload_half(0, (__global const half*)ublk);
                    uint gsh                   = (uint)gblk[2u] | ((uint)gblk[3u] << 8);
                    uint ush                   = (uint)ublk[2u] | ((uint)ublk[3u] << 8);
                    uint gsl4                  = ((__global const uint*)(gblk + 4u))[0];
                    uint usl4                  = ((__global const uint*)(ublk + 4u))[0];
                    uint gsl_b                 = (gsl4 >> ((ib >> 1) * 8u)) & 0xFFu;
                    uint usl_b                 = (usl4 >> ((ib >> 1) * 8u)) & 0xFFu;
                    float gdl                  = gd
                        * (float)((int)(((gsl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((gsh >> (2u * ib)) & 3u) << 4)) - 32);
                    float udl = ud
                        * (float)((int)(((usl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((ush >> (2u * ib)) & 3u) << 4)) - 32);
                    uint gq4    = ((__global const uint*)(gblk + 8u))[l];
                    uint uq4    = ((__global const uint*)(ublk + 8u))[l];
                    float4 gwlo = (float4)(lut[gq4 & 0x0Fu], lut[(gq4 >> 8) & 0x0Fu], lut[(gq4 >> 16) & 0x0Fu],
                        lut[(gq4 >> 24) & 0x0Fu]);
                    float4 gwhi = (float4)(lut[(gq4 >> 4) & 0x0Fu], lut[(gq4 >> 12) & 0x0Fu], lut[(gq4 >> 20) & 0x0Fu],
                        lut[(gq4 >> 28) & 0x0Fu]);
                    float4 uwlo = (float4)(lut[uq4 & 0x0Fu], lut[(uq4 >> 8) & 0x0Fu], lut[(uq4 >> 16) & 0x0Fu],
                        lut[(uq4 >> 24) & 0x0Fu]);
                    float4 uwhi = (float4)(lut[(uq4 >> 4) & 0x0Fu], lut[(uq4 >> 12) & 0x0Fu], lut[(uq4 >> 20) & 0x0Fu],
                        lut[(uq4 >> 28) & 0x0Fu]);
                    uint v_off  = b * 256u + ib * 32u + sub;

                    float4 vlo = vload4(0, x0 + v_off);
                    float4 vhi = vload4(0, x0 + v_off + 16u);
                    ag0        = fma(gdl, dot(gwlo, vlo) + dot(gwhi, vhi), ag0);
                    au0        = fma(udl, dot(uwlo, vlo) + dot(uwhi, vhi), au0);

                    vlo = vload4(0, x1 + v_off);
                    vhi = vload4(0, x1 + v_off + 16u);
                    ag1 = fma(gdl, dot(gwlo, vlo) + dot(gwhi, vhi), ag1);
                    au1 = fma(udl, dot(uwlo, vlo) + dot(uwhi, vhi), au1);

                    if (cnt >= 3u) {
                        vlo = vload4(0, x2 + v_off);
                        vhi = vload4(0, x2 + v_off + 16u);
                        ag2 = fma(gdl, dot(gwlo, vlo) + dot(gwhi, vhi), ag2);
                        au2 = fma(udl, dot(uwlo, vlo) + dot(uwhi, vhi), au2);
                    }
                    if (cnt == 4u) {
                        vlo = vload4(0, x3 + v_off);
                        vhi = vload4(0, x3 + v_off + 16u);
                        ag3 = fma(gdl, dot(gwlo, vlo) + dot(gwhi, vhi), ag3);
                        au3 = fma(udl, dot(uwlo, vlo) + dot(uwhi, vhi), au3);
                    }
                }
                float g = herald_amd_gfx1200_wave32_sum(ag0);
                float u = herald_amd_gfx1200_wave32_sum(au0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
                g = herald_amd_gfx1200_wave32_sum(ag1);
                u = herald_amd_gfx1200_wave32_sum(au1);
                if (l == 0u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                }
                if (cnt >= 3u) {
                    g = herald_amd_gfx1200_wave32_sum(ag2);
                    u = herald_amd_gfx1200_wave32_sum(au2);
                    if (l == 0u) {
                        dst[(size_t)s2 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                    }
                }
                if (cnt == 4u) {
                    g = herald_amd_gfx1200_wave32_sum(ag3);
                    u = herald_amd_gfx1200_wave32_sum(au3);
                    if (l == 0u) {
                        dst[(size_t)s3 * (size_t)rows + (size_t)r] = (g / (1.0f + exp(-g))) * u;
                    }
                }
            }
        }
    }
}

/// @brief 4-wave CSR expert-deduplicated small-batch `Q4_K` MoE matvec (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Uses multi-row 4-wave workgroups with a minimal-VGPR `cnt == 1` fast path and scalar accumulators.
///          Launch as `global = (row_groups * 128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats in canonical slot order.
/// @param[in] weights Contiguous 3D `Q4_K` expert weights.
/// @param[in] x Input activation buffer.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uints.
/// @param[in] sorted_slots CSR active slot indices `[active]` uints.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_moe_dedup_matvec_q4_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid                      = (uint)get_local_id(0);
    uint wid                      = lid >> 5;
    uint l                        = lid & 31u;
    uint num_r_groups             = (uint)get_num_groups(0);
    uint r_per_wg                 = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start                  = (uint)get_group_id(0) * r_per_wg;
    uint r_end                    = min(rows, r_start + r_per_wg);
    uint chunk                    = l >> 3;
    uint sub                      = (l & 7u) * 4u;
    uint blocks_per_row           = cols / 256u;
    size_t row_stride             = (size_t)blocks_per_row * 144u;
    __global const uchar* exp_ptr = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * row_stride);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        __global const float* x0 = x + (size_t)(s0 / x_group_size) * (size_t)cols;
        if (cnt == 1u) {
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0                      = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 144u;
                    float d                   = vload_half(0, (__global const half*)blk);
                    float dmin                = vload_half(1, (__global const half*)blk);
                    uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
                    uint q4w     = ((__global const uint*)(blk + 16u))[l];
                    float4 wlo   = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu),
                        (float)((q4w >> 16) & 0x0Fu), (float)((q4w >> 24) & 0x0Fu));
                    float4 whi   = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu),
                        (float)((q4w >> 20) & 0x0Fu), (float)((q4w >> 28) & 0x0Fu));
                    uint v_off   = b * 256u + chunk * 64u + sub;
                    float4 vlo   = vload4(0, x0 + v_off);
                    float4 vhi   = vload4(0, x0 + v_off + 32u);
                    float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    a0           = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, a0));
                    a0           = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, a0));
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
            }
        } else {
            uint s1                  = sorted_slots[p + 1u];
            uint s2                  = (cnt >= 3u) ? sorted_slots[p + 2u] : 0u;
            uint s3                  = (cnt == 4u) ? sorted_slots[p + 3u] : 0u;
            __global const float* x1 = x + (size_t)(s1 / x_group_size) * (size_t)cols;
            __global const float* x2 = (cnt >= 3u) ? (x + (size_t)(s2 / x_group_size) * (size_t)cols) : x0;
            __global const float* x3 = (cnt == 4u) ? (x + (size_t)(s3 / x_group_size) * (size_t)cols) : x0;
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 144u;
                    float d                   = vload_half(0, (__global const half*)blk);
                    float dmin                = vload_half(1, (__global const half*)blk);
                    uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
                    uint q4w   = ((__global const uint*)(blk + 16u))[l];
                    float4 wlo = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu),
                        (float)((q4w >> 16) & 0x0Fu), (float)((q4w >> 24) & 0x0Fu));
                    float4 whi = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu),
                        (float)((q4w >> 20) & 0x0Fu), (float)((q4w >> 28) & 0x0Fu));
                    float d0 = d * (float)sc0, m0f = -(dmin * (float)m0);
                    float d1 = d * (float)sc1, m1f = -(dmin * (float)m1);
                    uint v_off = b * 256u + chunk * 64u + sub;

                    float4 vlo = vload4(0, x0 + v_off);
                    float4 vhi = vload4(0, x0 + v_off + 32u);
                    a0         = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a0));
                    a0         = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a0));

                    vlo = vload4(0, x1 + v_off);
                    vhi = vload4(0, x1 + v_off + 32u);
                    a1  = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a1));
                    a1  = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a1));

                    if (cnt >= 3u) {
                        vlo = vload4(0, x2 + v_off);
                        vhi = vload4(0, x2 + v_off + 32u);
                        a2  = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a2));
                        a2  = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a2));
                    }
                    if (cnt == 4u) {
                        vlo = vload4(0, x3 + v_off);
                        vhi = vload4(0, x3 + v_off + 32u);
                        a3  = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a3));
                        a3  = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a3));
                    }
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
                res = herald_amd_gfx1200_wave32_sum(a1);
                if (l == 0u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = res;
                }
                if (cnt >= 3u) {
                    res = herald_amd_gfx1200_wave32_sum(a2);
                    if (l == 0u) {
                        dst[(size_t)s2 * (size_t)rows + (size_t)r] = res;
                    }
                }
                if (cnt == 4u) {
                    res = herald_amd_gfx1200_wave32_sum(a3);
                    if (l == 0u) {
                        dst[(size_t)s3 * (size_t)rows + (size_t)r] = res;
                    }
                }
            }
        }
    }
}

/// @brief 4-wave CSR expert-deduplicated small-batch `Q5_K` MoE matvec (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Uses multi-row 4-wave workgroups with a minimal-VGPR `cnt == 1` fast path and scalar accumulators.
///          Launch as `global = (row_groups * 128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats in canonical slot order.
/// @param[in] weights Contiguous 3D `Q5_K` expert weights.
/// @param[in] x Input activation buffer.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uints.
/// @param[in] sorted_slots CSR active slot indices `[active]` uints.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_moe_dedup_matvec_q5_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid                      = (uint)get_local_id(0);
    uint wid                      = lid >> 5;
    uint l                        = lid & 31u;
    uint num_r_groups             = (uint)get_num_groups(0);
    uint r_per_wg                 = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start                  = (uint)get_group_id(0) * r_per_wg;
    uint r_end                    = min(rows, r_start + r_per_wg);
    uint chunk                    = l >> 3;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint sh0                      = chunk * 2u;
    uint sh1                      = sh0 + 1u;
    uint blocks_per_row           = cols / 256u;
    size_t row_stride             = (size_t)blocks_per_row * 176u;
    __global const uchar* exp_ptr = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * row_stride);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        __global const float* x0 = x + (size_t)(s0 / x_group_size) * (size_t)cols;
        if (cnt == 1u) {
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0                      = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 176u;
                    float d                   = vload_half(0, (__global const half*)blk);
                    float dmin                = vload_half(1, (__global const half*)blk);
                    uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
                    uint qhw     = ((__global const uint*)(blk + 16u))[l8];
                    uint qlw     = ((__global const uint*)(blk + 48u))[l];
                    float4 wlo   = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
                        (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
                        (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
                        (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
                    float4 whi   = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
                        (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
                        (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
                        (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
                    uint v_off   = b * 256u + chunk * 64u + sub;
                    float4 vlo   = vload4(0, x0 + v_off);
                    float4 vhi   = vload4(0, x0 + v_off + 32u);
                    float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
                    float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
                    a0           = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, a0));
                    a0           = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, a0));
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
            }
        } else {
            uint s1                  = sorted_slots[p + 1u];
            uint s2                  = (cnt >= 3u) ? sorted_slots[p + 2u] : 0u;
            uint s3                  = (cnt == 4u) ? sorted_slots[p + 3u] : 0u;
            __global const float* x1 = x + (size_t)(s1 / x_group_size) * (size_t)cols;
            __global const float* x2 = (cnt >= 3u) ? (x + (size_t)(s2 / x_group_size) * (size_t)cols) : x0;
            __global const float* x3 = (cnt == 4u) ? (x + (size_t)(s3 / x_group_size) * (size_t)cols) : x0;
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 176u;
                    float d                   = vload_half(0, (__global const half*)blk);
                    float dmin                = vload_half(1, (__global const half*)blk);
                    uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
                    herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
                    uint qhw   = ((__global const uint*)(blk + 16u))[l8];
                    uint qlw   = ((__global const uint*)(blk + 48u))[l];
                    float4 wlo = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
                        (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
                        (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
                        (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
                    float4 whi = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
                        (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
                        (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
                        (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
                    float d0 = d * (float)sc0, m0f = -(dmin * (float)m0);
                    float d1 = d * (float)sc1, m1f = -(dmin * (float)m1);
                    uint v_off = b * 256u + chunk * 64u + sub;

                    float4 vlo = vload4(0, x0 + v_off);
                    float4 vhi = vload4(0, x0 + v_off + 32u);
                    a0         = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a0));
                    a0         = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a0));

                    vlo = vload4(0, x1 + v_off);
                    vhi = vload4(0, x1 + v_off + 32u);
                    a1  = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a1));
                    a1  = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a1));

                    if (cnt >= 3u) {
                        vlo = vload4(0, x2 + v_off);
                        vhi = vload4(0, x2 + v_off + 32u);
                        a2  = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a2));
                        a2  = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a2));
                    }
                    if (cnt == 4u) {
                        vlo = vload4(0, x3 + v_off);
                        vhi = vload4(0, x3 + v_off + 32u);
                        a3  = fma(d0, dot(wlo, vlo), fma(m0f, vlo.x + vlo.y + vlo.z + vlo.w, a3));
                        a3  = fma(d1, dot(whi, vhi), fma(m1f, vhi.x + vhi.y + vhi.z + vhi.w, a3));
                    }
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
                res = herald_amd_gfx1200_wave32_sum(a1);
                if (l == 0u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = res;
                }
                if (cnt >= 3u) {
                    res = herald_amd_gfx1200_wave32_sum(a2);
                    if (l == 0u) {
                        dst[(size_t)s2 * (size_t)rows + (size_t)r] = res;
                    }
                }
                if (cnt == 4u) {
                    res = herald_amd_gfx1200_wave32_sum(a3);
                    if (l == 0u) {
                        dst[(size_t)s3 * (size_t)rows + (size_t)r] = res;
                    }
                }
            }
        }
    }
}

/// @brief 4-wave CSR expert-deduplicated small-batch `Q6_K` MoE matvec (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Uses byte-safe `vload4` on 210-byte `Q6_K` super-blocks, multi-row 4-wave workgroups,
///          a minimal-VGPR `cnt == 1` fast path, and scalar accumulators.
///          Launch as `global = (row_groups * 128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats in canonical slot order.
/// @param[in] weights Contiguous 3D `Q6_K` expert weights (`210` B / `256` elems).
/// @param[in] x Input activation buffer.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uints.
/// @param[in] sorted_slots CSR active slot indices `[active]` uints.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_moe_dedup_matvec_q6_k(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid                      = (uint)get_local_id(0);
    uint wid                      = lid >> 5;
    uint l                        = lid & 31u;
    uint num_r_groups             = (uint)get_num_groups(0);
    uint r_per_wg                 = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start                  = (uint)get_group_id(0) * r_per_wg;
    uint r_end                    = min(rows, r_start + r_per_wg);
    uint n                        = l >> 4;
    uint pair                     = (l >> 3) & 1u;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint is                       = l8 >> 2;
    uint sh_lo                    = pair * 2u;
    uint sh_hi                    = sh_lo + 4u;
    uint sc_base                  = n * 8u + is + pair * 2u;
    uint blocks_per_row           = cols / 256u;
    size_t row_stride             = (size_t)blocks_per_row * 210u;
    __global const uchar* exp_ptr = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * row_stride);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        __global const float* x0 = x + (size_t)(s0 / x_group_size) * (size_t)cols;
        if (cnt == 1u) {
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0                      = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 210u;
                    __global const char* sc   = (__global const char*)(blk + 192u);
                    float d                   = vload_half(104, (__global const half*)blk);
                    float d_lo                = d * (float)sc[sc_base];
                    float d_hi                = d * (float)sc[sc_base + 4u];
                    uchar4 ql4                = vload4(0, blk + n * 64u + pair * 32u + sub);
                    uchar4 qh4                = vload4(0, blk + 128u + n * 32u + sub);
                    float4 wlo = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
                        (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
                        (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
                        (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
                    float4 whi = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
                        (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
                        (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
                        (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
                    uint v_off = b * 256u + n * 128u + pair * 32u + sub;
                    float4 vlo = vload4(0, x0 + v_off);
                    float4 vhi = vload4(0, x0 + v_off + 64u);
                    a0         = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), a0));
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
            }
        } else {
            uint s1                  = sorted_slots[p + 1u];
            uint s2                  = (cnt >= 3u) ? sorted_slots[p + 2u] : 0u;
            uint s3                  = (cnt == 4u) ? sorted_slots[p + 3u] : 0u;
            __global const float* x1 = x + (size_t)(s1 / x_group_size) * (size_t)cols;
            __global const float* x2 = (cnt >= 3u) ? (x + (size_t)(s2 / x_group_size) * (size_t)cols) : x0;
            __global const float* x3 = (cnt == 4u) ? (x + (size_t)(s3 / x_group_size) * (size_t)cols) : x0;
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 210u;
                    __global const char* sc   = (__global const char*)(blk + 192u);
                    float d                   = vload_half(104, (__global const half*)blk);
                    float d_lo                = d * (float)sc[sc_base];
                    float d_hi                = d * (float)sc[sc_base + 4u];
                    uchar4 ql4                = vload4(0, blk + n * 64u + pair * 32u + sub);
                    uchar4 qh4                = vload4(0, blk + 128u + n * 32u + sub);
                    float4 wlo = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
                        (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
                        (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
                        (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
                    float4 whi = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
                        (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
                        (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
                        (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
                    uint v_off = b * 256u + n * 128u + pair * 32u + sub;

                    float4 vlo = vload4(0, x0 + v_off);
                    float4 vhi = vload4(0, x0 + v_off + 64u);
                    a0         = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), a0));

                    vlo = vload4(0, x1 + v_off);
                    vhi = vload4(0, x1 + v_off + 64u);
                    a1  = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), a1));

                    if (cnt >= 3u) {
                        vlo = vload4(0, x2 + v_off);
                        vhi = vload4(0, x2 + v_off + 64u);
                        a2  = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), a2));
                    }
                    if (cnt == 4u) {
                        vlo = vload4(0, x3 + v_off);
                        vhi = vload4(0, x3 + v_off + 64u);
                        a3  = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), a3));
                    }
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
                res = herald_amd_gfx1200_wave32_sum(a1);
                if (l == 0u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = res;
                }
                if (cnt >= 3u) {
                    res = herald_amd_gfx1200_wave32_sum(a2);
                    if (l == 0u) {
                        dst[(size_t)s2 * (size_t)rows + (size_t)r] = res;
                    }
                }
                if (cnt == 4u) {
                    res = herald_amd_gfx1200_wave32_sum(a3);
                    if (l == 0u) {
                        dst[(size_t)s3 * (size_t)rows + (size_t)r] = res;
                    }
                }
            }
        }
    }
}

/// @brief 4-wave CSR expert-deduplicated small-batch `IQ4_XS` MoE matvec (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Uses multi-row 4-wave workgroups with a minimal-VGPR `cnt == 1` fast path and scalar accumulators.
///          Launch as `global = (row_groups * 128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active * rows]` floats in canonical slot order.
/// @param[in] weights Contiguous 3D `IQ4_XS` expert weights.
/// @param[in] x Input activation buffer.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uints.
/// @param[in] sorted_slots CSR active slot indices `[active]` uints.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_moe_dedup_matvec_iq4_xs(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid = (uint)get_local_id(0);
    __local float lut[16];
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    uint wid                      = lid >> 5;
    uint l                        = lid & 31u;
    uint num_r_groups             = (uint)get_num_groups(0);
    uint r_per_wg                 = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start                  = (uint)get_group_id(0) * r_per_wg;
    uint r_end                    = min(rows, r_start + r_per_wg);
    uint ib                       = l >> 2;
    uint sub                      = (l & 3u) * 4u;
    uint blocks_per_row           = cols / 256u;
    size_t row_stride             = (size_t)blocks_per_row * 136u;
    __global const uchar* exp_ptr = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * row_stride);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        __global const float* x0 = x + (size_t)(s0 / x_group_size) * (size_t)cols;
        if (cnt == 1u) {
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0                      = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 136u;
                    float d                   = vload_half(0, (__global const half*)blk);
                    uint sh                   = (uint)blk[2u] | ((uint)blk[3u] << 8);
                    uint sl4                  = ((__global const uint*)(blk + 4u))[0];
                    uint sl_byte              = (sl4 >> ((ib >> 1) * 8u)) & 0xFFu;
                    float dl                  = d
                        * (float)((int)(((sl_byte >> (4u * (ib & 1u))) & 0x0Fu) | (((sh >> (2u * ib)) & 3u) << 4))
                            - 32);
                    uint q4w   = ((__global const uint*)(blk + 8u))[l];
                    float4 wlo = (float4)(lut[q4w & 0x0Fu], lut[(q4w >> 8) & 0x0Fu], lut[(q4w >> 16) & 0x0Fu],
                        lut[(q4w >> 24) & 0x0Fu]);
                    float4 whi = (float4)(lut[(q4w >> 4) & 0x0Fu], lut[(q4w >> 12) & 0x0Fu], lut[(q4w >> 20) & 0x0Fu],
                        lut[(q4w >> 28) & 0x0Fu]);
                    uint v_off = b * 256u + ib * 32u + sub;
                    float4 vlo = vload4(0, x0 + v_off);
                    float4 vhi = vload4(0, x0 + v_off + 16u);
                    a0         = fma(dl, dot(wlo, vlo) + dot(whi, vhi), a0);
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
            }
        } else {
            uint s1                  = sorted_slots[p + 1u];
            uint s2                  = (cnt >= 3u) ? sorted_slots[p + 2u] : 0u;
            uint s3                  = (cnt == 4u) ? sorted_slots[p + 3u] : 0u;
            __global const float* x1 = x + (size_t)(s1 / x_group_size) * (size_t)cols;
            __global const float* x2 = (cnt >= 3u) ? (x + (size_t)(s2 / x_group_size) * (size_t)cols) : x0;
            __global const float* x3 = (cnt == 4u) ? (x + (size_t)(s3 / x_group_size) * (size_t)cols) : x0;
            for (uint r = r_start + wid; r < r_end; r += 4u) {
                __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
                float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
                for (uint b = 0u; b < blocks_per_row; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 136u;
                    float d                   = vload_half(0, (__global const half*)blk);
                    uint sh                   = (uint)blk[2u] | ((uint)blk[3u] << 8);
                    uint sl4                  = ((__global const uint*)(blk + 4u))[0];
                    uint sl_byte              = (sl4 >> ((ib >> 1) * 8u)) & 0xFFu;
                    float dl                  = d
                        * (float)((int)(((sl_byte >> (4u * (ib & 1u))) & 0x0Fu) | (((sh >> (2u * ib)) & 3u) << 4))
                            - 32);
                    uint q4w   = ((__global const uint*)(blk + 8u))[l];
                    float4 wlo = (float4)(lut[q4w & 0x0Fu], lut[(q4w >> 8) & 0x0Fu], lut[(q4w >> 16) & 0x0Fu],
                        lut[(q4w >> 24) & 0x0Fu]);
                    float4 whi = (float4)(lut[(q4w >> 4) & 0x0Fu], lut[(q4w >> 12) & 0x0Fu], lut[(q4w >> 20) & 0x0Fu],
                        lut[(q4w >> 28) & 0x0Fu]);
                    uint v_off = b * 256u + ib * 32u + sub;

                    float4 vlo = vload4(0, x0 + v_off);
                    float4 vhi = vload4(0, x0 + v_off + 16u);
                    a0         = fma(dl, dot(wlo, vlo) + dot(whi, vhi), a0);

                    vlo = vload4(0, x1 + v_off);
                    vhi = vload4(0, x1 + v_off + 16u);
                    a1  = fma(dl, dot(wlo, vlo) + dot(whi, vhi), a1);

                    if (cnt >= 3u) {
                        vlo = vload4(0, x2 + v_off);
                        vhi = vload4(0, x2 + v_off + 16u);
                        a2  = fma(dl, dot(wlo, vlo) + dot(whi, vhi), a2);
                    }
                    if (cnt == 4u) {
                        vlo = vload4(0, x3 + v_off);
                        vhi = vload4(0, x3 + v_off + 16u);
                        a3  = fma(dl, dot(wlo, vlo) + dot(whi, vhi), a3);
                    }
                }
                float res = herald_amd_gfx1200_wave32_sum(a0);
                if (l == 0u) {
                    dst[(size_t)s0 * (size_t)rows + (size_t)r] = res;
                }
                res = herald_amd_gfx1200_wave32_sum(a1);
                if (l == 0u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = res;
                }
                if (cnt >= 3u) {
                    res = herald_amd_gfx1200_wave32_sum(a2);
                    if (l == 0u) {
                        dst[(size_t)s2 * (size_t)rows + (size_t)r] = res;
                    }
                }
                if (cnt == 4u) {
                    res = herald_amd_gfx1200_wave32_sum(a3);
                    if (l == 0u) {
                        dst[(size_t)s3 * (size_t)rows + (size_t)r] = res;
                    }
                }
            }
        }
    }
}

/// @brief Stage 1 of Wave32 Split-K sparse FlashDecoding gathering from `selected_indices` (`REQ-008`, `REQ-019`,
/// `OCL-005`).
/// @details Reuses `herald_gqa_splitk_combine` as stage 2. Launch with `local = (32 * waves, 1)`
///          and `global = (ceil(num_q_heads / waves) * 32 * waves, split_k)` for `head_dim == 256`.
/// @param[out] partial_out Unnormalized numerator scratch `[num_q_heads, split_k, 256]`.
/// @param[out] partial_max Per-split running max scratch `[num_q_heads, split_k]`.
/// @param[out] partial_denom Per-split running denominator scratch `[num_q_heads, split_k]`.
/// @param[in] q Query tensor `[num_q_heads, 256]`.
/// @param[in] k_cache Byte-addressed token-major key cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] v_cache Byte-addressed token-major value cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] selected_indices Selected KV positions `[max_selected]` (`uint`).
/// @param[in] selected_count Valid selected position count `[1]` (`uint`).
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] split_k Number of sequence-axis partitions per head.
/// @param[in] scale Attention scaling factor (`1 / sqrt(256)`).
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_gqa_sparse_splitk_stage1(__global float* partial_out, __global float* partial_max,
    __global float* partial_denom, __global const float* q, __global const uchar* k_cache,
    __global const uchar* v_cache, __global const uint* selected_indices, __global const uint* selected_count,
    uint num_q_heads, uint num_kv_heads, uint split_k, float scale, uint kv_type)
{
    // OCL-005-07 keeps position order. A uniform Q4_0 branch removes format tests from each cache read.
    if (kv_type == 3u) {
        herald_amd_gfx1200_gqa_range(partial_out, partial_max, partial_denom, q, k_cache, v_cache, selected_indices,
            num_q_heads, num_kv_heads, selected_count[0], split_k, scale, 3u, true);
    } else {
        herald_amd_gfx1200_gqa_range(partial_out, partial_max, partial_denom, q, k_cache, v_cache, selected_indices,
            num_q_heads, num_kv_heads, selected_count[0], split_k, scale, kv_type, true);
    }
}

/// @brief RDNA 4 Wave32 16x16x16 WMMA tiled QSA pooled-key indexer scorer (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Processes `BT = 32` query tokens by `BP = 64` pooled key blocks per 4-wave workgroup with
///          workgroup-uniform causal tile skip and bank-conflict-free LDS stride `72`.
///          Launch as `global = (ceil(max_pools / 64) * 128, ceil(batch / 32)), local = (128, 1)`
///          with `(idx_dim % 16) == 0`.
/// @param[out] scores Output score matrix `[batch, max_pools]` (`float`).
/// @param[in] idx_q Indexer query vectors `[batch, idx_heads, idx_dim]` (`float`).
/// @param[in] idx_k_pool_cache Pooled indexer key cache `[max_pools, idx_dim]` (`half`).
/// @param[in] pos_start Starting sequence position of token `0`.
/// @param[in] max_pools Stride between per-token rows in `scores`.
/// @param[in] idx_heads Number of indexer query heads.
/// @param[in] idx_dim Indexer head dimension (multiple of `16`).
/// @param[in] compress_ratio Cells per pooled block.
/// @param[in] batch Number of query tokens in the batch.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_qsa_score_pools_wmma(__global float* scores, __global const float* idx_q,
    __global const half* idx_k_pool_cache, uint pos_start, uint max_pools, uint idx_heads, uint idx_dim,
    uint compress_ratio, uint batch)
{
    uint b_base = (uint)get_group_id(0) * 64u;
    uint t_base = (uint)get_group_id(1) * 32u;
    uint t_end  = min(batch, t_base + 32u);
    uint max_np = (pos_start + t_end) / compress_ratio;
    uint lid    = (uint)get_local_id(0);

    // Workgroup-uniform causal tile skip: fill -1.0f for strictly future pool blocks and exit before LDS barriers.
    if (b_base >= max_np) {
        uint b_end = min(max_pools, b_base + 64u);
        uint b_cnt = b_end - b_base;
        uint total = (t_end - t_base) * b_cnt;
        for (uint idx = lid; idx < total; idx += 128u) {
            uint tr                                                                   = idx / b_cnt;
            uint bc                                                                   = idx - tr * b_cnt;
            scores[(size_t)(t_base + tr) * (size_t)max_pools + (size_t)(b_base + bc)] = -1.0f;
        }
        return;
    }

    uint wid    = lid >> 5;
    uint lane   = lid & 31u;
    uint lane16 = lane & 15u;
    uint hgrp   = lane >> 4;
    uint wt     = wid >> 1;
    uint wb     = wid & 1u;

    __local half Q_s[32][72];
    __local half K_s[64][72];

    float8 tot0 = (float8)(0.0f);
    float8 tot1 = (float8)(0.0f);

    for (uint h = 0u; h < idx_heads; ++h) {
        float8 acc0 = (float8)(0.0f);
        float8 acc1 = (float8)(0.0f);
        for (uint d_base = 0u; d_base < idx_dim; d_base += 64u) {
            uint d_cnt = min(64u, idx_dim - d_base);

            // Cooperative coalesced load of Q[t_base..+32, h, d_base..+64] as FP16.
            for (uint idx = lid; idx < 32u * 16u; idx += 128u) {
                uint r   = idx >> 4;
                uint d4  = (idx & 15u) * 4u;
                uint t   = t_base + r;
                half4 qh = (half4)(0.0h);
                if (t < batch && d4 < d_cnt) {
                    size_t q_off
                        = ((size_t)t * (size_t)idx_heads + (size_t)h) * (size_t)idx_dim + (size_t)(d_base + d4);
                    qh = convert_half4(vload4(0, idx_q + q_off));
                }
                vstore4(qh, 0, &Q_s[r][d4]);
            }

            // Cooperative coalesced load of K_pool[b_base..+64, d_base..+64] (already FP16).
            for (uint idx = lid; idx < 64u * 16u; idx += 128u) {
                uint r   = idx >> 4;
                uint d4  = (idx & 15u) * 4u;
                uint b   = b_base + r;
                half4 kh = (half4)(0.0h);
                if (b < max_pools && d4 < d_cnt) {
                    size_t k_off = (size_t)b * (size_t)idx_dim + (size_t)(d_base + d4);
                    kh           = vload4(0, idx_k_pool_cache + k_off);
                }
                vstore4(kh, 0, &K_s[r][d4]);
            }
            barrier(CLK_LOCAL_MEM_FENCE);

            if (t_base + wt * 16u < batch) {
                for (uint kk = 0u; kk < d_cnt; kk += 16u) {
                    uint k_off = kk + hgrp * 8u;
                    half8 a    = vload8(0, &Q_s[wt * 16u + lane16][k_off]);
                    half8 kb0  = vload8(0, &K_s[wb * 32u + lane16][k_off]);
                    half8 kb1  = vload8(0, &K_s[wb * 32u + 16u + lane16][k_off]);
                    acc0       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, kb0, acc0);
                    acc1       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a, kb1, acc1);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        tot0 += fmax(acc0, (float8)(0.0f));
        tot1 += fmax(acc1, (float8)(0.0f));
    }

    float inv_sqrt = rsqrt((float)idx_dim);
    uint t0        = t_base + wt * 16u + hgrp * 8u;
    uint b0        = b_base + wb * 32u + lane16;
    uint b1        = b0 + 16u;
    float v0[8]    = { tot0.s0, tot0.s1, tot0.s2, tot0.s3, tot0.s4, tot0.s5, tot0.s6, tot0.s7 };
    float v1[8]    = { tot1.s0, tot1.s1, tot1.s2, tot1.s3, tot1.s4, tot1.s5, tot1.s6, tot1.s7 };
    for (uint i = 0u; i < 8u; ++i) {
        uint t = t0 + i;
        if (t < batch) {
            uint np        = (pos_start + t + 1u) / compress_ratio;
            size_t row_off = (size_t)t * (size_t)max_pools;
            if (b0 < max_pools) {
                scores[row_off + (size_t)b0] = (b0 < np) ? (v0[i] * inv_sqrt) : -1.0f;
            }
            if (b1 < max_pools) {
                scores[row_off + (size_t)b1] = (b1 < np) ? (v1[i] * inv_sqrt) : -1.0f;
            }
        }
    }
}

/// @brief Compute an inclusive prefix and a group total for 256 work items.
/// @details Each wave publishes one sum. Callers synchronise before reusing the eight entries (`OCL-005-15`).
/// @param[in] value Unsigned count or two packed counts for this lane.
/// @param[out] totals Local storage for eight wave sums.
/// @return Inclusive prefix and total for all eight waves.
/// @satisfies OCL-005-15
static inline uint2 herald_amd_gfx1200_pool_scan(uint value, __local uint* totals)
{
    const uint lid  = (uint)get_local_id(0);
    const uint wave = lid >> 5;
    const uint lane = lid & 31u;
    // Scan two independent rows. The upper row then adds the lower row total.
    value += as_uint(__builtin_amdgcn_mov_dpp(as_int(value), 0x111, 15, 15, true));
    value += as_uint(__builtin_amdgcn_mov_dpp(as_int(value), 0x112, 15, 15, true));
    value += as_uint(__builtin_amdgcn_mov_dpp(as_int(value), 0x114, 15, 15, true));
    value += as_uint(__builtin_amdgcn_mov_dpp(as_int(value), 0x118, 15, 15, true));
    const uint lower = as_uint(__builtin_amdgcn_ds_bpermute(15 * 4, as_int(value)));
    value += lane >= 16u ? lower : 0u;
    if (lane == 31u)
        totals[wave] = value;
    barrier(CLK_LOCAL_MEM_FENCE);
    uint sum = 0u;
#pragma unroll
    for (uint i = 0u; i < 8u; ++i) {
        const uint count = totals[i];
        value += i < wave ? count : 0u;
        sum += count;
    }
    return (uint2)(value, sum);
}

/// @brief Find the score threshold and the remaining quota for equal scores.
/// @details Scan the histogram in descending digit order. Only the bin containing the rank updates the state
/// (`OCL-005-15`).
/// @param[in] scores Non-negative pool scores for the current token.
/// @param[in] count Complete pool count.
/// @param[in] top Number of pools to retain.
/// @param[in,out] scratch Local histogram, eight wave sums, score key and rank.
/// @return Threshold key and number of ties to include.
/// @satisfies OCL-005-15
static inline uint2 herald_amd_gfx1200_pool_threshold(
    __global const float* scores, uint count, uint top, __local uint* scratch)
{
    const uint lid   = (uint)get_local_id(0);
    const uint digit = 255u - lid;
    uint prefix      = 0u;
    uint rank        = top;
    uint mask        = 0u;
    for (int shift = 24; shift >= 0; shift -= 8) {
        scratch[lid] = 0u;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (size_t i = lid; i < count; i += 256u) {
            const float score = scores[i];
            const uint key    = score > 0.0f ? as_uint(score) : 0u;
            if ((key & mask) == prefix)
                atomic_inc(&scratch[(key >> shift) & 255u]);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        const uint bin = scratch[digit];
        const uint end = herald_amd_gfx1200_pool_scan(bin, scratch + 256u).x;
        if (end >= rank && end - bin < rank) {
            scratch[264] = prefix | (digit << shift);
            scratch[265] = rank - (end - bin);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        prefix = scratch[264];
        rank   = scratch[265];
        mask |= 255u << shift;
    }
    return (uint2)(prefix, rank);
}

/// @brief Select sparse attention pools for one token per 256-item group.
/// @details Preserve ascending positions and resolve equal keys by the lower pool index (`OCL-005-15`).
/// @param[out] out_indices Selected positions with one row per token.
/// @param[out] out_counts Number of valid positions in each row.
/// @param[in] scores Pool score rows.
/// @param[in] pos_start First token position.
/// @param[in] max_pools Score row stride.
/// @param[in] compress_ratio Positions per complete pool.
/// @param[in] top_pools Number of complete pools to keep.
/// @param[in] max_selected Output row stride.
/// @satisfies OCL-005-15
__kernel void herald_amd_gfx1200_qsa_select_topk_pools(__global uint* out_indices, __global uint* out_counts,
    __global const float* scores, uint pos_start, uint max_pools, uint compress_ratio, uint top_pools,
    uint max_selected)
{
    const uint t       = (uint)get_group_id(0);
    const uint lid     = (uint)get_local_id(0);
    const uint length  = pos_start + t + 1u;
    const uint count   = length / compress_ratio;
    __global uint* dst = out_indices + (size_t)t * max_selected;
    if (count <= top_pools) {
        for (size_t i = lid; i < length; i += 256u)
            dst[i] = (uint)i;
        if (lid == 0u)
            out_counts[t] = length;
        return;
    }

    __local uint scratch[266];
    __global const float* row = scores + (size_t)t * max_pools;
    const uint2 cutoff        = herald_amd_gfx1200_pool_threshold(row, count, top_pools, scratch);
    uint greater              = 0u;
    uint equal                = 0u;
    for (size_t base = 0; base < count; base += 256u) {
        const size_t i    = base + lid;
        const float score = i < count ? row[i] : 0.0f;
        const uint key    = score > 0.0f ? as_uint(score) : 0u;
        // Each field sums at most 256 flags. Unpack before accumulating across chunks.
        const uint flags = i >= count ? 0u : (uint)(key > cutoff.x) + ((uint)(key == cutoff.x) << 16);
        const uint2 scan = herald_amd_gfx1200_pool_scan(flags, scratch + 256u);
        const uint ties  = equal + (scan.x >> 16);
        if (flags == 1u || (flags != 0u && ties <= cutoff.y)) {
            const uint block = greater + (scan.x & 65535u) + min(ties, cutoff.y) - 1u;
            for (uint m = 0u; m < compress_ratio; ++m)
                dst[block * compress_ratio + m] = (uint)i * compress_ratio + m;
        }
        greater += scan.y & 65535u;
        equal += scan.y >> 16;
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    const uint tail = length - count * compress_ratio;
    const uint kept = top_pools * compress_ratio;
    for (size_t i = lid; i < tail; i += 256u)
        dst[kept + i] = count * compress_ratio + (uint)i;
    if (lid == 0u)
        out_counts[t] = kept + tail;
}

/// @brief Wave32 coalesced QSA pooled-key indexer scorer for small batches (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details One Wave32 per pooled block `b` with zero LDS and zero barriers, loading `idx_k_pool_cache`
///          once when `idx_dim == 128`. Launch as
///          `global = (ceil(max_pools / 4) * 128, batch), local = (128, 1)` with `(idx_dim % 128) == 0`.
/// @param[out] scores Output score matrix `[batch, max_pools]` (`float`).
/// @param[in] idx_q Indexer query vectors `[batch, idx_heads, idx_dim]` (`float`).
/// @param[in] idx_k_pool_cache Pooled indexer key cache `[max_pools, idx_dim]` (`half`).
/// @param[in] pos_start Starting sequence position of token `0`.
/// @param[in] max_pools Stride between per-token rows in `scores`.
/// @param[in] idx_heads Number of indexer query heads.
/// @param[in] idx_dim Indexer head dimension (multiple of `128`).
/// @param[in] compress_ratio Cells per pooled block.
/// @satisfies OCL-005-07
__kernel void herald_amd_gfx1200_qsa_score_pools_wave32(__global float* scores, __global const float* idx_q,
    __global const half* idx_k_pool_cache, uint pos_start, uint max_pools, uint idx_heads, uint idx_dim,
    uint compress_ratio)
{
    uint lid  = (uint)get_local_id(0);
    uint wid  = lid >> 5;
    uint lane = lid & 31u;
    uint b    = (uint)get_group_id(0) * 4u + wid;
    uint t    = (uint)get_group_id(1);
    if (b >= max_pools) {
        return;
    }
    uint num_pools = (pos_start + t + 1u) / compress_ratio;
    if (b >= num_pools) {
        if (lane == 0u) {
            scores[(size_t)t * (size_t)max_pools + (size_t)b] = -1.0f;
        }
        return;
    }

    float inv_sqrt    = rsqrt((float)idx_dim);
    size_t k_base     = (size_t)b * (size_t)idx_dim;
    size_t q_tok_base = (size_t)t * (size_t)idx_heads * (size_t)idx_dim;
    float total       = 0.0f;

    if (idx_dim == 128u) {
        float4 kv = vload_half4(0, idx_k_pool_cache + k_base + (size_t)(lane * 4u));
        for (uint h = 0u; h < idx_heads; ++h) {
            float4 qv   = vload4(0, idx_q + q_tok_base + (size_t)h * 128u + (size_t)(lane * 4u));
            float dot_v = herald_amd_gfx1200_wave32_sum(dot(qv, kv));
            if (dot_v > 0.0f) {
                total += dot_v;
            }
        }
    } else {
        for (uint h = 0u; h < idx_heads; ++h) {
            size_t q_base = q_tok_base + (size_t)h * (size_t)idx_dim;
            float acc     = 0.0f;
            for (uint d = lane * 4u; d < idx_dim; d += 128u) {
                float4 qv = vload4(0, idx_q + q_base + (size_t)d);
                float4 kv = vload_half4(0, idx_k_pool_cache + k_base + (size_t)d);
                acc       = fma(qv.x, kv.x, fma(qv.y, kv.y, fma(qv.z, kv.z, fma(qv.w, kv.w, acc))));
            }
            float dot_v = herald_amd_gfx1200_wave32_sum(acc);
            if (dot_v > 0.0f) {
                total += dot_v;
            }
        }
    }

    if (lane == 0u) {
        scores[(size_t)t * (size_t)max_pools + (size_t)b] = total * inv_sqrt;
    }
}

/// @brief Decode four contiguous values from a packed Q4_0 attention head.
/// @details OpenCL C 1.2 section 6.12.7 permits two-byte alignment for the paired unsigned short load.
///          GGUF Q4_0 stores the second group of sixteen values in the upper nibbles (OCL-005-26).
/// @param[in] cache Packed key or value cache.
/// @param[in] head_off Byte offset of the selected 256-element head.
/// @param[in] part Four-element fragment index in the range 0 to 63.
/// @return Four scaled values in column order.
/// @satisfies OCL-005-26
static inline float4 herald_amd_gfx1200_sparse_q4(__global const uchar* cache, size_t head_off, uint part)
{
    __global const uchar* block = cache + head_off + (part >> 3) * 18u;
    float d                     = vload_half(0, (__global const half*)block);
    uint packed                 = as_uint(vload2(part & 3u, (__global const ushort*)(block + 2u)));
    // Each byte contributes one nibble. Mask after the shift to discard bits from its neighbour.
    uchar4 levels = as_uchar4((packed >> (part & 4u)) & 0x0f0f0f0fu);
    return d * (convert_float4(levels) - 8.0f);
}

/// @brief Wave32 GQA-tiled batched sparse attention for `head_dim == 256` (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Groups up to 8 query heads sharing the same KV head per workgroup (`local = (local_waves * 32, 1)`,
///          `global = (num_q_heads * 32, batch)` where `local_waves` divides `num_q_heads / num_kv_heads`).
///          Eight waves share packed Q4_0 rows and preserve the ordered score reduction (OCL-005-14).
///          Other formats share local memory when the group contains multiple waves.
/// @param[out] out Output tensor `[batch, num_q_heads, 256]` (`float`).
/// @param[in] q Query tensor `[batch, num_q_heads, 256]` (`float`).
/// @param[in] k_cache Byte-addressed key cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] v_cache Byte-addressed value cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] selected_indices Selected KV positions `[batch, max_selected]` (`uint`).
/// @param[in] selected_counts Valid selected counts `[batch]` (`uint`).
/// @param[in] max_selected Stride between per-token rows in `selected_indices`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] scale Attention scaling factor (`1 / sqrt(256)`).
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @satisfies OCL-005-07
/// @satisfies OCL-005-26
__kernel void herald_amd_gfx1200_gqa_batch_sparse(__global float* out, __global const float* q,
    __global const uchar* k_cache, __global const uchar* v_cache, __global const uint* selected_indices,
    __global const uint* selected_counts, uint max_selected, uint num_q_heads, uint num_kv_heads, float scale,
    uint kv_type)
{
    uint lid                     = (uint)get_local_id(0);
    uint lane                    = lid & 31u;
    uint wave                    = lid >> 5;
    uint local_size              = (uint)get_local_size(0);
    uint waves_per_wg            = local_size >> 5;
    uint qh                      = (uint)get_group_id(0) * waves_per_wg + wave;
    uint b                       = (uint)get_group_id(1);
    uint group_size              = num_q_heads / num_kv_heads;
    uint kvh                     = qh / group_size;
    uint count                   = selected_counts[b];
    __global const uint* tok_idx = selected_indices + (size_t)b * (size_t)max_selected;
    size_t q4_base               = ((size_t)b * (size_t)num_q_heads + (size_t)qh) * 64u;
    size_t row_bytes             = herald_kv_bytes(kv_type, (size_t)num_kv_heads * 256u);
    size_t head_bytes            = herald_kv_bytes(kv_type, 256u);
    size_t kvh_byte_off          = (size_t)kvh * head_bytes;

    __global const float4* q4 = (__global const float4*)q;
    float4 q_lo               = q4[q4_base + lane];
    float4 q_hi               = q4[q4_base + 32u + lane];
    float4 acc_lo             = (float4)(0.0f);
    float4 acc_hi             = (float4)(0.0f);
    float running_max         = -FLT_MAX;
    float running_denom       = 0.0f;

    __local float4 tile[8 * 128];
    __local float4* k_lds = tile;
    __local float4* v_lds = tile + 64;

    if (kv_type == 3u && waves_per_wg == 8u) {
        // OCL-005-26. Each pair of waves reads one head. Four waves supply both operands for one position.
        uint item                   = lid & 127u;
        __global const uchar* cache = item < 64u ? k_cache : v_cache;
        for (uint base = 0u; base < count;) {
            uint span = min(8u, count - base);
#pragma unroll
            for (uint j = lid >> 7; j < 8u; j += 2u) {
                if (j < span) {
                    uint pos              = tok_idx[base + j];
                    size_t head_off       = (size_t)pos * row_bytes + kvh_byte_off;
                    tile[j * 128u + item] = herald_amd_gfx1200_sparse_q4(cache, head_off, item & 63u);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            // Keep the original online softmax order. Only the workgroup-uniform valid prefix has producers.
            for (uint j = 0u; j < span; ++j) {
                uint idx      = j * 128u + lane;
                float4 k_lo   = tile[idx];
                float4 k_hi   = tile[idx + 32u];
                float score   = herald_amd_gfx1200_sparse_sum(dot(q_lo, k_lo) + dot(q_hi, k_hi)) * scale;
                float new_max = (base + j == 0u) ? score : fmax(running_max, score);
                float rescale = (base + j == 0u) ? 0.0f : exp(running_max - new_max);
                float w       = exp(score - new_max);
                running_denom = fma(running_denom, rescale, w);
                running_max   = new_max;
                float4 v_lo   = tile[idx + 64u];
                float4 v_hi   = tile[idx + 96u];
                acc_lo        = fma(acc_lo, (float4)(rescale), (float4)(w)*v_lo);
                acc_hi        = fma(acc_hi, (float4)(rescale), (float4)(w)*v_hi);
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            base += span;
        }
    } else if (waves_per_wg == 1u) {
        for (uint i = 0u; i < count; ++i) {
            uint pos        = tok_idx[i];
            size_t head_off = (size_t)pos * row_bytes + kvh_byte_off;
            float4 k_lo     = herald_kv_load4_256(k_cache, head_off, lane, kv_type);
            float4 k_hi     = herald_kv_load4_256(k_cache, head_off, lane + 32u, kv_type);
            float score     = herald_amd_gfx1200_wave32_sum(dot(q_lo, k_lo) + dot(q_hi, k_hi)) * scale;
            float new_max   = (i == 0u) ? score : fmax(running_max, score);
            float rescale   = (i == 0u) ? 0.0f : exp(running_max - new_max);
            float w         = exp(score - new_max);
            running_denom   = fma(running_denom, rescale, w);
            running_max     = new_max;
            float4 v_lo     = herald_kv_load4_256(v_cache, head_off, lane, kv_type);
            float4 v_hi     = herald_kv_load4_256(v_cache, head_off, lane + 32u, kv_type);
            acc_lo          = fma(acc_lo, (float4)(rescale), (float4)(w)*v_lo);
            acc_hi          = fma(acc_hi, (float4)(rescale), (float4)(w)*v_hi);
        }
    } else {
        // Workgroup-uniform branch: waves_per_wg divides group_size so all waves share kvh and count.
        for (uint i = 0u; i < count; ++i) {
            uint pos        = tok_idx[i];
            size_t head_off = (size_t)pos * row_bytes + kvh_byte_off;
            for (uint idx = lid; idx < 128u; idx += local_size) {
                if (idx < 64u) {
                    k_lds[idx] = herald_kv_load4_256(k_cache, head_off, idx, kv_type);
                } else {
                    uint v_idx   = idx - 64u;
                    v_lds[v_idx] = herald_kv_load4_256(v_cache, head_off, v_idx, kv_type);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            float4 k_lo   = k_lds[lane];
            float4 k_hi   = k_lds[32u + lane];
            float score   = herald_amd_gfx1200_wave32_sum(dot(q_lo, k_lo) + dot(q_hi, k_hi)) * scale;
            float new_max = (i == 0u) ? score : fmax(running_max, score);
            float rescale = (i == 0u) ? 0.0f : exp(running_max - new_max);
            float w       = exp(score - new_max);
            running_denom = fma(running_denom, rescale, w);
            running_max   = new_max;
            float4 v_lo   = v_lds[lane];
            float4 v_hi   = v_lds[32u + lane];
            acc_lo        = fma(acc_lo, (float4)(rescale), (float4)(w)*v_lo);
            acc_hi        = fma(acc_hi, (float4)(rescale), (float4)(w)*v_hi);
            barrier(CLK_LOCAL_MEM_FENCE);
        }
    }

    float inv_d              = (running_denom > 0.0f) ? (1.0f / running_denom) : 0.0f;
    __global float4* o4      = (__global float4*)out;
    o4[q4_base + lane]       = acc_lo * inv_d;
    o4[q4_base + 32u + lane] = acc_hi * inv_d;
}

// ============================================================================
// Tiered Hot/Cold (VRAM + PinnedHostZeroCopy) Wave32 MoE Remap Kernels
// (REQ-008, REQ-019, COMP-002, OCL-002, OCL-005)
// ============================================================================

/// @brief Wave32 tiered expert-indexed `Q4_K` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-005`).
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights_vram Hot `Q4_K` expert weight tensor in VRAM.
/// @param[in] weights_host Cold `Q4_K` expert weight tensor in pinned host zero-copy memory.
/// @param[in] expert_remap Device `int32_t[numExperts]` hot/cold remap table.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_moe_matvec_tiered_q4_k(__global float* dst, __global const uchar* weights_vram,
    __global const uchar* weights_host, __global const int* expert_remap, __global const float* x,
    __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    int rm                        = expert_remap[expert_ids[k]];
    __global const uchar* base_w  = (rm >= 0) ? weights_vram : weights_host;
    uint e                        = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    uint chunk                    = l >> 3;
    uint sub                      = (l & 7u) * 4u;
    uint blocks_per_row           = cols / 256u;
    __global const uchar* row_ptr = base_w + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 144u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc                     = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 144u;
        float d                   = vload_half(0, (__global const half*)blk);
        float dmin                = vload_half(1, (__global const half*)blk);
        uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
        uint q4w     = ((__global const uint*)(blk + 16u))[l];
        uint v_off   = b * 256u + chunk * 64u + sub;
        float4 vlo   = vload4(0, v + v_off);
        float4 vhi   = vload4(0, v + v_off + 32u);
        float4 wlo   = (float4)((float)(q4w & 0x0Fu), (float)((q4w >> 8) & 0x0Fu), (float)((q4w >> 16) & 0x0Fu),
            (float)((q4w >> 24) & 0x0Fu));
        float4 whi   = (float4)((float)((q4w >> 4) & 0x0Fu), (float)((q4w >> 12) & 0x0Fu), (float)((q4w >> 20) & 0x0Fu),
            (float)((q4w >> 28) & 0x0Fu));
        float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
        acc          = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc));
        acc          = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc));
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Wave32 tiered expert-indexed `Q5_K` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-005`).
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights_vram Hot `Q5_K` expert weight tensor in VRAM.
/// @param[in] weights_host Cold `Q5_K` expert weight tensor in pinned host zero-copy memory.
/// @param[in] expert_remap Device `int32_t[numExperts]` hot/cold remap table.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_moe_matvec_tiered_q5_k(__global float* dst, __global const uchar* weights_vram,
    __global const uchar* weights_host, __global const int* expert_remap, __global const float* x,
    __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    int rm                        = expert_remap[expert_ids[k]];
    __global const uchar* base_w  = (rm >= 0) ? weights_vram : weights_host;
    uint e                        = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    uint chunk                    = l >> 3;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint sh0                      = chunk * 2u;
    uint sh1                      = sh0 + 1u;
    uint blocks_per_row           = cols / 256u;
    __global const uchar* row_ptr = base_w + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 176u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc                     = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 176u;
        float d                   = vload_half(0, (__global const half*)blk);
        float dmin                = vload_half(1, (__global const half*)blk);
        uint sc0 = 0u, m0 = 0u, sc1 = 0u, m1 = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(blk + 4u, chunk, &sc0, &m0, &sc1, &m1);
        uint qhw     = ((__global const uint*)(blk + 16u))[l8];
        uint qlw     = ((__global const uint*)(blk + 48u))[l];
        uint v_off   = b * 256u + chunk * 64u + sub;
        float4 vlo   = vload4(0, v + v_off);
        float4 vhi   = vload4(0, v + v_off + 32u);
        float4 wlo   = (float4)((float)((qlw & 0x0Fu) | (((qhw >> sh0) & 1u) << 4)),
            (float)(((qlw >> 8) & 0x0Fu) | (((qhw >> (8u + sh0)) & 1u) << 4)),
            (float)(((qlw >> 16) & 0x0Fu) | (((qhw >> (16u + sh0)) & 1u) << 4)),
            (float)(((qlw >> 24) & 0x0Fu) | (((qhw >> (24u + sh0)) & 1u) << 4)));
        float4 whi   = (float4)((float)(((qlw >> 4) & 0x0Fu) | (((qhw >> sh1) & 1u) << 4)),
            (float)(((qlw >> 12) & 0x0Fu) | (((qhw >> (8u + sh1)) & 1u) << 4)),
            (float)(((qlw >> 20) & 0x0Fu) | (((qhw >> (16u + sh1)) & 1u) << 4)),
            (float)(((qlw >> 28) & 0x0Fu) | (((qhw >> (24u + sh1)) & 1u) << 4)));
        float sum_lo = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi = vhi.x + vhi.y + vhi.z + vhi.w;
        acc          = fma(d * (float)sc0, dot(wlo, vlo), fma(-(dmin * (float)m0), sum_lo, acc));
        acc          = fma(d * (float)sc1, dot(whi, vhi), fma(-(dmin * (float)m1), sum_hi, acc));
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Wave32 tiered expert-indexed `Q6_K` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-005`).
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights_vram Hot `Q6_K` expert weight tensor in VRAM.
/// @param[in] weights_host Cold `Q6_K` expert weight tensor in pinned host zero-copy memory.
/// @param[in] expert_remap Device `int32_t[numExperts]` hot/cold remap table.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_moe_matvec_tiered_q6_k(__global float* dst, __global const uchar* weights_vram,
    __global const uchar* weights_host, __global const int* expert_remap, __global const float* x,
    __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    int rm                        = expert_remap[expert_ids[k]];
    __global const uchar* base_w  = (rm >= 0) ? weights_vram : weights_host;
    uint e                        = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    uint n                        = l >> 4;
    uint pair                     = (l >> 3) & 1u;
    uint l8                       = l & 7u;
    uint sub                      = l8 * 4u;
    uint is                       = l8 >> 2;
    uint sh_lo                    = pair * 2u;
    uint sh_hi                    = sh_lo + 4u;
    uint sc_base                  = n * 8u + is + pair * 2u;
    uint blocks_per_row           = cols / 256u;
    __global const uchar* row_ptr = base_w + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 210u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    float acc                     = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 210u;
        __global const char* sc   = (__global const char*)(blk + 192u);
        float d                   = vload_half(104, (__global const half*)blk);
        float d_lo                = d * (float)sc[sc_base];
        float d_hi                = d * (float)sc[sc_base + 4u];
        uchar4 ql4                = vload4(0, blk + n * 64u + pair * 32u + sub);
        uchar4 qh4                = vload4(0, blk + 128u + n * 32u + sub);
        float4 wlo                = (float4)((float)((int)((ql4.x & 0x0Fu) | (((qh4.x >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.y & 0x0Fu) | (((qh4.y >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.z & 0x0Fu) | (((qh4.z >> sh_lo) & 3u) << 4)) - 32),
            (float)((int)((ql4.w & 0x0Fu) | (((qh4.w >> sh_lo) & 3u) << 4)) - 32));
        float4 whi                = (float4)((float)((int)((ql4.x >> 4) | (((qh4.x >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.y >> 4) | (((qh4.y >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.z >> 4) | (((qh4.z >> sh_hi) & 3u) << 4)) - 32),
            (float)((int)((ql4.w >> 4) | (((qh4.w >> sh_hi) & 3u) << 4)) - 32));
        uint v_off                = b * 256u + n * 128u + pair * 32u + sub;
        float4 vlo                = vload4(0, v + v_off);
        float4 vhi                = vload4(0, v + v_off + 64u);
        acc                       = fma(d_lo, dot(wlo, vlo), fma(d_hi, dot(whi, vhi), acc));
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Wave32 tiered expert-indexed `IQ4_XS` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-005`).
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] weights_vram Hot `IQ4_XS` expert weight tensor in VRAM.
/// @param[in] weights_host Cold `IQ4_XS` expert weight tensor in pinned host zero-copy memory.
/// @param[in] expert_remap Device `int32_t[numExperts]` hot/cold remap table.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] x_group_size Number of consecutive expert slots sharing one input slice.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_moe_matvec_tiered_iq4_xs(__global float* dst, __global const uchar* weights_vram,
    __global const uchar* weights_host, __global const int* expert_remap, __global const float* x,
    __global const uint* expert_ids, uint rows, uint cols, uint x_group_size)
{
    uint r                        = (uint)get_group_id(0);
    uint k                        = (uint)get_group_id(1);
    uint l                        = (uint)get_local_id(0);
    int rm                        = expert_remap[expert_ids[k]];
    __global const uchar* base_w  = (rm >= 0) ? weights_vram : weights_host;
    uint e                        = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    uint ib                       = l >> 2;
    uint sub                      = (l & 3u) * 4u;
    uint blocks_per_row           = cols / 256u;
    __global const uchar* row_ptr = base_w + (((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 136u);
    __global const float* v       = x + (size_t)(k / x_group_size) * (size_t)cols;
    __local float lut[16];
    if (l < 16u) {
        lut[l] = (float)k_iq4_nl_lut[l];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    float acc = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 136u;
        float d                   = vload_half(0, (__global const half*)blk);
        uint sh                   = (uint)blk[2u] | ((uint)blk[3u] << 8);
        uint sl4                  = ((__global const uint*)(blk + 4u))[0];
        uint sl_byte              = (sl4 >> ((ib >> 1) * 8u)) & 0xFFu;
        int ls                    = (int)(((sl_byte >> (4u * (ib & 1u))) & 0x0Fu) | (((sh >> (2u * ib)) & 3u) << 4));
        float dl                  = d * (float)(ls - 32);
        uint q4w                  = ((__global const uint*)(blk + 8u))[l];
        uint v_off                = b * 256u + ib * 32u + sub;
        float4 vlo                = vload4(0, v + v_off);
        float4 vhi                = vload4(0, v + v_off + 16u);
        float4 wlo
            = (float4)(lut[q4w & 0x0Fu], lut[(q4w >> 8) & 0x0Fu], lut[(q4w >> 16) & 0x0Fu], lut[(q4w >> 24) & 0x0Fu]);
        float4 whi = (float4)(lut[(q4w >> 4) & 0x0Fu], lut[(q4w >> 12) & 0x0Fu], lut[(q4w >> 20) & 0x0Fu],
            lut[(q4w >> 28) & 0x0Fu]);
        acc        = fma(dl, dot(wlo, vlo) + dot(whi, vhi), acc);
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = acc;
    }
}

/// @brief Wave32 tiered fused expert-indexed `Q4_K` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-005`).
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] gate_vram Hot `Q4_K` gate weights in VRAM.
/// @param[in] gate_host Cold `Q4_K` gate weights in pinned host zero-copy memory.
/// @param[in] up_vram Hot `Q4_K` up weights in VRAM.
/// @param[in] up_host Cold `Q4_K` up weights in pinned host zero-copy memory.
/// @param[in] expert_remap Device `int32_t[numExperts]` hot/cold remap table.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_moe_fused_swiglu_tiered_q4_k(__global float* dst, __global const uchar* gate_vram,
    __global const uchar* gate_host, __global const uchar* up_vram, __global const uchar* up_host,
    __global const int* expert_remap, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k)
{
    uint r                       = (uint)get_group_id(0);
    uint k                       = (uint)get_group_id(1);
    uint l                       = (uint)get_local_id(0);
    int rm                       = expert_remap[expert_ids[k]];
    __global const uchar* base_g = (rm >= 0) ? gate_vram : gate_host;
    __global const uchar* base_u = (rm >= 0) ? up_vram : up_host;
    uint e                       = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    uint chunk                   = l >> 3;
    uint sub                     = (l & 7u) * 4u;
    uint blocks_per_row          = cols / 256u;
    size_t row_off               = ((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 144u;
    __global const uchar* g_ptr  = base_g + row_off;
    __global const uchar* u_ptr  = base_u + row_off;
    float acc_g                  = 0.0f;
    float acc_u                  = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gblk = g_ptr + (size_t)b * 144u;
        __global const uchar* ublk = u_ptr + (size_t)b * 144u;
        float gd                   = vload_half(0, (__global const half*)gblk);
        float gm                   = vload_half(1, (__global const half*)gblk);
        float ud                   = vload_half(0, (__global const half*)ublk);
        float um                   = vload_half(1, (__global const half*)ublk);
        uint gsc0 = 0u, gm0 = 0u, gsc1 = 0u, gm1 = 0u;
        uint usc0 = 0u, um0 = 0u, usc1 = 0u, um1 = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(gblk + 4u, chunk, &gsc0, &gm0, &gsc1, &gm1);
        herald_amd_gfx1200_unpack_k4_chunk(ublk + 4u, chunk, &usc0, &um0, &usc1, &um1);
        uint gq4                    = ((__global const uint*)(gblk + 16u))[l];
        uint uq4                    = ((__global const uint*)(ublk + 16u))[l];
        uint v_off                  = b * 256u + chunk * 64u + sub;
        __global const float* x_tok = x + (size_t)(k / top_k) * (size_t)cols;
        float4 vlo                  = vload4(0, x_tok + v_off);
        float4 vhi                  = vload4(0, x_tok + v_off + 32u);
        float sum_lo                = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi                = vhi.x + vhi.y + vhi.z + vhi.w;
        float4 gwlo = (float4)((float)(gq4 & 0x0Fu), (float)((gq4 >> 8) & 0x0Fu), (float)((gq4 >> 16) & 0x0Fu),
            (float)((gq4 >> 24) & 0x0Fu));
        float4 gwhi = (float4)((float)((gq4 >> 4) & 0x0Fu), (float)((gq4 >> 12) & 0x0Fu), (float)((gq4 >> 20) & 0x0Fu),
            (float)((gq4 >> 28) & 0x0Fu));
        float4 uwlo = (float4)((float)(uq4 & 0x0Fu), (float)((uq4 >> 8) & 0x0Fu), (float)((uq4 >> 16) & 0x0Fu),
            (float)((uq4 >> 24) & 0x0Fu));
        float4 uwhi = (float4)((float)((uq4 >> 4) & 0x0Fu), (float)((uq4 >> 12) & 0x0Fu), (float)((uq4 >> 20) & 0x0Fu),
            (float)((uq4 >> 28) & 0x0Fu));
        acc_g       = fma(gd * (float)gsc0, dot(gwlo, vlo), fma(-(gm * (float)gm0), sum_lo, acc_g));
        acc_g       = fma(gd * (float)gsc1, dot(gwhi, vhi), fma(-(gm * (float)gm1), sum_hi, acc_g));
        acc_u       = fma(ud * (float)usc0, dot(uwlo, vlo), fma(-(um * (float)um0), sum_lo, acc_u));
        acc_u       = fma(ud * (float)usc1, dot(uwhi, vhi), fma(-(um * (float)um1), sum_hi, acc_u));
    }
    acc_g = herald_amd_gfx1200_wave32_sum(acc_g);
    acc_u = herald_amd_gfx1200_wave32_sum(acc_u);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

/// @brief Wave32 tiered fused expert-indexed `Q5_K` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-005`).
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] gate_vram Hot `Q5_K` gate weights in VRAM.
/// @param[in] gate_host Cold `Q5_K` gate weights in pinned host zero-copy memory.
/// @param[in] up_vram Hot `Q5_K` up weights in VRAM.
/// @param[in] up_host Cold `Q5_K` up weights in pinned host zero-copy memory.
/// @param[in] expert_remap Device `int32_t[numExperts]` hot/cold remap table.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_moe_fused_swiglu_tiered_q5_k(__global float* dst, __global const uchar* gate_vram,
    __global const uchar* gate_host, __global const uchar* up_vram, __global const uchar* up_host,
    __global const int* expert_remap, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k)
{
    uint r                       = (uint)get_group_id(0);
    uint k                       = (uint)get_group_id(1);
    uint l                       = (uint)get_local_id(0);
    int rm                       = expert_remap[expert_ids[k]];
    __global const uchar* base_g = (rm >= 0) ? gate_vram : gate_host;
    __global const uchar* base_u = (rm >= 0) ? up_vram : up_host;
    uint e                       = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    uint chunk                   = l >> 3;
    uint l8                      = l & 7u;
    uint sub                     = l8 * 4u;
    uint sh0                     = chunk * 2u;
    uint sh1                     = sh0 + 1u;
    uint blocks_per_row          = cols / 256u;
    size_t row_off               = ((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 176u;
    __global const uchar* g_ptr  = base_g + row_off;
    __global const uchar* u_ptr  = base_u + row_off;
    float acc_g                  = 0.0f;
    float acc_u                  = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gblk = g_ptr + (size_t)b * 176u;
        __global const uchar* ublk = u_ptr + (size_t)b * 176u;
        float gd                   = vload_half(0, (__global const half*)gblk);
        float gm                   = vload_half(1, (__global const half*)gblk);
        float ud                   = vload_half(0, (__global const half*)ublk);
        float um                   = vload_half(1, (__global const half*)ublk);
        uint gsc0 = 0u, gm0 = 0u, gsc1 = 0u, gm1 = 0u;
        uint usc0 = 0u, um0 = 0u, usc1 = 0u, um1 = 0u;
        herald_amd_gfx1200_unpack_k4_chunk(gblk + 4u, chunk, &gsc0, &gm0, &gsc1, &gm1);
        herald_amd_gfx1200_unpack_k4_chunk(ublk + 4u, chunk, &usc0, &um0, &usc1, &um1);
        uint gqhw                   = ((__global const uint*)(gblk + 16u))[l8];
        uint gqlw                   = ((__global const uint*)(gblk + 48u))[l];
        uint uqhw                   = ((__global const uint*)(ublk + 16u))[l8];
        uint uqlw                   = ((__global const uint*)(ublk + 48u))[l];
        uint v_off                  = b * 256u + chunk * 64u + sub;
        __global const float* x_tok = x + (size_t)(k / top_k) * (size_t)cols;
        float4 vlo                  = vload4(0, x_tok + v_off);
        float4 vhi                  = vload4(0, x_tok + v_off + 32u);
        float sum_lo                = vlo.x + vlo.y + vlo.z + vlo.w;
        float sum_hi                = vhi.x + vhi.y + vhi.z + vhi.w;
        float4 gwlo                 = (float4)((float)((gqlw & 0x0Fu) | (((gqhw >> sh0) & 1u) << 4)),
            (float)(((gqlw >> 8) & 0x0Fu) | (((gqhw >> (8u + sh0)) & 1u) << 4)),
            (float)(((gqlw >> 16) & 0x0Fu) | (((gqhw >> (16u + sh0)) & 1u) << 4)),
            (float)(((gqlw >> 24) & 0x0Fu) | (((gqhw >> (24u + sh0)) & 1u) << 4)));
        float4 gwhi                 = (float4)((float)(((gqlw >> 4) & 0x0Fu) | (((gqhw >> sh1) & 1u) << 4)),
            (float)(((gqlw >> 12) & 0x0Fu) | (((gqhw >> (8u + sh1)) & 1u) << 4)),
            (float)(((gqlw >> 20) & 0x0Fu) | (((gqhw >> (16u + sh1)) & 1u) << 4)),
            (float)(((gqlw >> 28) & 0x0Fu) | (((gqhw >> (24u + sh1)) & 1u) << 4)));
        float4 uwlo                 = (float4)((float)((uqlw & 0x0Fu) | (((uqhw >> sh0) & 1u) << 4)),
            (float)(((uqlw >> 8) & 0x0Fu) | (((uqhw >> (8u + sh0)) & 1u) << 4)),
            (float)(((uqlw >> 16) & 0x0Fu) | (((uqhw >> (16u + sh0)) & 1u) << 4)),
            (float)(((uqlw >> 24) & 0x0Fu) | (((uqhw >> (24u + sh0)) & 1u) << 4)));
        float4 uwhi                 = (float4)((float)(((uqlw >> 4) & 0x0Fu) | (((uqhw >> sh1) & 1u) << 4)),
            (float)(((uqlw >> 12) & 0x0Fu) | (((uqhw >> (8u + sh1)) & 1u) << 4)),
            (float)(((uqlw >> 20) & 0x0Fu) | (((uqhw >> (16u + sh1)) & 1u) << 4)),
            (float)(((uqlw >> 28) & 0x0Fu) | (((uqhw >> (24u + sh1)) & 1u) << 4)));
        acc_g                       = fma(gd * (float)gsc0, dot(gwlo, vlo), fma(-(gm * (float)gm0), sum_lo, acc_g));
        acc_g                       = fma(gd * (float)gsc1, dot(gwhi, vhi), fma(-(gm * (float)gm1), sum_hi, acc_g));
        acc_u                       = fma(ud * (float)usc0, dot(uwlo, vlo), fma(-(um * (float)um0), sum_lo, acc_u));
        acc_u                       = fma(ud * (float)usc1, dot(uwhi, vhi), fma(-(um * (float)um1), sum_hi, acc_u));
    }
    acc_g = herald_amd_gfx1200_wave32_sum(acc_g);
    acc_u = herald_amd_gfx1200_wave32_sum(acc_u);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

/// @brief Wave32 tiered fused expert-indexed `IQ4_XS` SwiGLU projection (`REQ-008`, `REQ-019`, `OCL-005`).
/// @param[out] dst Output buffer `[active * rows]` floats.
/// @param[in] gate_vram Hot `IQ4_XS` gate weights in VRAM.
/// @param[in] gate_host Cold `IQ4_XS` gate weights in pinned host zero-copy memory.
/// @param[in] up_vram Hot `IQ4_XS` up weights in VRAM.
/// @param[in] up_host Cold `IQ4_XS` up weights in pinned host zero-copy memory.
/// @param[in] expert_remap Device `int32_t[numExperts]` hot/cold remap table.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Device array of `active` expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension per expert (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_moe_fused_swiglu_tiered_iq4_xs(__global float* dst, __global const uchar* gate_vram,
    __global const uchar* gate_host, __global const uchar* up_vram, __global const uchar* up_host,
    __global const int* expert_remap, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k)
{
    uint r                       = (uint)get_group_id(0);
    uint k                       = (uint)get_group_id(1);
    uint l                       = (uint)get_local_id(0);
    int rm                       = expert_remap[expert_ids[k]];
    __global const uchar* base_g = (rm >= 0) ? gate_vram : gate_host;
    __global const uchar* base_u = (rm >= 0) ? up_vram : up_host;
    uint e                       = (rm >= 0) ? (uint)rm : (uint)(-rm - 1);
    uint ib                      = l >> 2;
    uint sub                     = (l & 3u) * 4u;
    uint blocks_per_row          = cols / 256u;
    size_t row_off               = ((size_t)e * (size_t)rows + (size_t)r) * (size_t)blocks_per_row * 136u;
    __global const uchar* g_ptr  = base_g + row_off;
    __global const uchar* u_ptr  = base_u + row_off;
    __local float lut[16];
    if (l < 16u) {
        lut[l] = (float)k_iq4_nl_lut[l];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    float acc_g = 0.0f;
    float acc_u = 0.0f;
    for (uint b = 0u; b < blocks_per_row; ++b) {
        __global const uchar* gblk = g_ptr + (size_t)b * 136u;
        __global const uchar* ublk = u_ptr + (size_t)b * 136u;
        float gd                   = vload_half(0, (__global const half*)gblk);
        uint gsh                   = (uint)gblk[2u] | ((uint)gblk[3u] << 8);
        uint gsl4                  = ((__global const uint*)(gblk + 4u))[0];
        uint gsl_b                 = (gsl4 >> ((ib >> 1) * 8u)) & 0xFFu;
        int gls                    = (int)(((gsl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((gsh >> (2u * ib)) & 3u) << 4));
        float gdl                  = gd * (float)(gls - 32);
        uint gq4                   = ((__global const uint*)(gblk + 8u))[l];

        float ud   = vload_half(0, (__global const half*)ublk);
        uint ush   = (uint)ublk[2u] | ((uint)ublk[3u] << 8);
        uint usl4  = ((__global const uint*)(ublk + 4u))[0];
        uint usl_b = (usl4 >> ((ib >> 1) * 8u)) & 0xFFu;
        int uls    = (int)(((usl_b >> (4u * (ib & 1u))) & 0x0Fu) | (((ush >> (2u * ib)) & 3u) << 4));
        float udl  = ud * (float)(uls - 32);
        uint uq4   = ((__global const uint*)(ublk + 8u))[l];

        uint v_off                  = b * 256u + ib * 32u + sub;
        __global const float* x_tok = x + (size_t)(k / top_k) * (size_t)cols;
        float4 vlo                  = vload4(0, x_tok + v_off);
        float4 vhi                  = vload4(0, x_tok + v_off + 16u);
        float4 gwlo
            = (float4)(lut[gq4 & 0x0Fu], lut[(gq4 >> 8) & 0x0Fu], lut[(gq4 >> 16) & 0x0Fu], lut[(gq4 >> 24) & 0x0Fu]);
        float4 gwhi = (float4)(lut[(gq4 >> 4) & 0x0Fu], lut[(gq4 >> 12) & 0x0Fu], lut[(gq4 >> 20) & 0x0Fu],
            lut[(gq4 >> 28) & 0x0Fu]);
        float4 uwlo
            = (float4)(lut[uq4 & 0x0Fu], lut[(uq4 >> 8) & 0x0Fu], lut[(uq4 >> 16) & 0x0Fu], lut[(uq4 >> 24) & 0x0Fu]);
        float4 uwhi = (float4)(lut[(uq4 >> 4) & 0x0Fu], lut[(uq4 >> 12) & 0x0Fu], lut[(uq4 >> 20) & 0x0Fu],
            lut[(uq4 >> 28) & 0x0Fu]);
        acc_g       = fma(gdl, dot(gwlo, vlo) + dot(gwhi, vhi), acc_g);
        acc_u       = fma(udl, dot(uwlo, vlo) + dot(uwhi, vhi), acc_u);
    }
    acc_g = herald_amd_gfx1200_wave32_sum(acc_g);
    acc_u = herald_amd_gfx1200_wave32_sum(acc_u);
    if (l == 0u) {
        dst[(size_t)k * (size_t)rows + (size_t)r] = (acc_g / (1.0f + exp(-acc_g))) * acc_u;
    }
}

// ============================================================================
// Wave32 Native FP16 GEMV & RDNA4 Kernel Overrides (REQ-008, REQ-019, OCL-005)
// ============================================================================

/// @brief 4-wave native `F16` matrix-vector product with zero-LDS `ds_bpermute` reduction (`OCL-005`).
/// @details Launch as `global = ceil(rows/4) * 128, local = 128` (1 row/wave, `2 x vload_half4`).
/// @param[out] dst Output buffer (`rows` floats).
/// @param[in] weights Row-major `half` weight matrix `[rows, cols]`.
/// @param[in] vec Input activation vector (`cols` floats).
/// @param[in] rows Output row count.
/// @param[in] cols Inner dimension length.
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_matvec_f16(
    __global float* dst, __global const half* weights, __global const float* vec, uint rows, uint cols)
{
    uint lid = (uint)get_local_id(0);
    uint l   = lid & 31u;
    uint r   = (uint)get_group_id(0) * 4u + (lid >> 5);
    if (r >= rows) {
        return;
    }
    __global const half* row = weights + (size_t)r * (size_t)cols;
    float acc                = 0.0f;
    for (uint c = l * 8u; c + 8u <= cols; c += 256u) {
        float4 w0 = vload_half4(0, row + c);
        float4 w1 = vload_half4(0, row + c + 4u);
        float4 x0 = vload4(0, vec + c);
        float4 x1 = vload4(0, vec + c + 4u);
        acc += dot(w0, x0) + dot(w1, x1);
    }
    uint tail_base = (cols / 8u) * 8u;
    for (uint c = tail_base + l; c < cols; c += 32u) {
        acc = fma(vload_half(0, row + c), vec[c], acc);
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[r] = acc;
    }
}

/// @brief Register-resident RDNA 4 Gated DeltaNet batch kernel with per-step state snapshots (`OCL-005`).
/// @details Loads each `128x128` head state into VGPRs once, steps across `t = 0..batch-1`, writes
///          `snap0..snap6` directly from registers without re-reading global state, and
///          flushes final `state` once at exit. Matches the 17-argument ABI of `herald_gated_deltanet_batch_snap`.
/// @param[out] out Output buffer `[batch, num_heads, 128]`.
/// @param[in,out] state Recurrent state buffer `[num_heads, 128, 128]`.
/// @param[in] q Queries `[batch, num_heads, 128]`.
/// @param[in] k Keys `[batch, num_heads, 128]`.
/// @param[in] v Values `[batch, num_heads, 128]`.
/// @param[in] decay Per-step decay `[batch, num_heads]`.
/// @param[in] beta Per-step write gate `[batch, num_heads]`.
/// @param[out] snap0 State snapshot after step `t = 0`.
/// @param[out] snap1 State snapshot after step `t = 1` (used when `batch > 2`).
/// @param[out] snap2 State snapshot after step `t = 2` (used when `batch > 3`).
/// @param[out] snap3 State snapshot after step `t = 3` (used when `batch > 4`).
/// @param[out] snap4 State snapshot after step `t = 4` (used when `batch > 5`).
/// @param[out] snap5 State snapshot after step `t = 5` (used when `batch > 6`).
/// @param[out] snap6 State snapshot after step `t = 6` (used when `batch > 7`).
/// @param[in] num_heads Number of DeltaNet value heads.
/// @param[in] head_dim Head dimension (must be `128`).
/// @param[in] batch Number of tokens to verify (`2..8`).
/// @satisfies OCL-005-08
__kernel void herald_amd_gfx1200_gated_deltanet_batch_snap(__global float* out, __global float* state,
    __global const float* q, __global const float* k, __global const float* v, __global const float* decay,
    __global const float* beta, __global float* snap0, __global float* snap1, __global float* snap2,
    __global float* snap3, __global float* snap4, __global float* snap5, __global float* snap6, uint num_heads,
    uint head_dim, uint batch)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads || head_dim != 128u) {
        return;
    }
    uint lid           = (uint)get_local_id(0);
    uint j             = lid & 127u;
    uint half_r        = lid >> 7;
    uint r_base        = half_r * 64u;
    uint vec_total     = num_heads * 128u;
    size_t head_stride = (size_t)(128u * 128u);
    size_t s_base      = (size_t)h * head_stride;

    __local float k_loc[128];
    __local float q_loc[128];
    __local float half_pred[128];
    __local float half_acc[128];

    float s[64];
#pragma unroll
    for (uint i = 0u; i < 64u; ++i) {
        s[i] = state[s_base + (size_t)(r_base + i) * 128u + (size_t)j];
    }

    for (uint t = 0u; t < batch; ++t) {
        size_t vec_base = (size_t)t * (size_t)vec_total + (size_t)(h * 128u);
        size_t h_idx    = (size_t)t * (size_t)num_heads + (size_t)h;
        float g         = decay[h_idx];
        float b         = beta[h_idx];
        if (half_r == 0u) {
            k_loc[j] = k[vec_base + j];
        } else {
            q_loc[j] = q[vec_base + j];
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float pred_part = 0.0f;
#pragma unroll
        for (uint i = 0u; i < 64u; ++i) {
            pred_part = fma(s[i] * g, k_loc[r_base + i], pred_part);
        }
        if (half_r == 1u) {
            half_pred[j] = pred_part;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        if (half_r == 0u) {
            half_pred[j] = b * (v[vec_base + j] - (pred_part + half_pred[j]));
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float b_err              = half_pred[j];
        float acc_part           = 0.0f;
        __global float* snap_dst = (t == 0u)
            ? snap0
            : ((t == 1u && batch > 2u)
                      ? snap1
                      : ((t == 2u && batch > 3u)
                                ? snap2
                                : ((t == 3u && batch > 4u)
                                          ? snap3
                                          : ((t == 4u && batch > 5u)
                                                    ? snap4
                                                    : ((t == 5u && batch > 6u)
                                                              ? snap5
                                                              : ((t == 6u && batch > 7u) ? snap6
                                                                                         : (__global float*)0))))));
#pragma unroll
        for (uint i = 0u; i < 64u; ++i) {
            s[i] = fma(s[i], g, b_err * k_loc[r_base + i]);
            if (snap_dst != (__global float*)0) {
                snap_dst[s_base + (size_t)(r_base + i) * 128u + (size_t)j] = s[i];
            }
            acc_part = fma(s[i], q_loc[r_base + i], acc_part);
        }
        if (half_r == 1u) {
            half_acc[j] = acc_part;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        if (half_r == 0u) {
            out[vec_base + j] = acc_part + half_acc[j];
        }
    }

#pragma unroll
    for (uint i = 0u; i < 64u; ++i) {
        state[s_base + (size_t)(r_base + i) * 128u + (size_t)j] = s[i];
    }
}

/// @brief Wave32 RDNA 4 causal batched GQA attention for `head_dim == 128` (`REQ-008`, `REQ-009`, `REQ-021`,
/// `OCL-005`).
/// @details Runs one Wave32 per `(q_head, batch_idx)` with zero LDS and zero barriers, replacing the
///          generic scalar fallback used by DFlash2 (`head_dim == 128`).
/// @param[out] out Output attention buffer `[batch, num_q_heads, 128]`.
/// @param[in] q Query buffer `[batch, num_q_heads, 128]`.
/// @param[in] k_cache Byte-addressed key cache `[max_seq, num_kv_heads, 128]`.
/// @param[in] v_cache Byte-addressed value cache `[max_seq, num_kv_heads, 128]`.
/// @param[in] dims Packed `(num_q_heads, num_kv_heads, seq_len, kv_type)`.
/// @param[in] scale Attention logit scale (`1 / sqrt(128)`).
/// @param[in] qh Query head index.
/// @param[in] b Batch token index.
/// @satisfies OCL-005-08
static inline void herald_amd_gfx1200_gqa_batch_128(__global float* out, __global const float* q,
    __global const uchar* k_cache, __global const uchar* v_cache, uint4 dims, float scale, uint qh, uint b)
{
    uint lane           = (uint)get_local_id(0) & 31u;
    uint kvh            = qh / (dims.x / dims.y);
    size_t q4_base      = ((size_t)b * (size_t)dims.x + (size_t)qh) * 32u;
    size_t row_bytes    = herald_kv_bytes(dims.w, (size_t)dims.y * 128u);
    size_t kvh_byte_off = (size_t)kvh * herald_kv_bytes(dims.w, 128u);

    __global const float4* q4 = (__global const float4*)q;
    float4 q_lo               = q4[q4_base + lane];
    float4 acc_lo             = (float4)(0.0f);
    float running_max         = -FLT_MAX;
    float running_denom       = 0.0f;

    for (uint t = 0u; t < dims.z; ++t) {
        size_t head_off = (size_t)t * row_bytes + kvh_byte_off;
        float4 k_lo     = herald_kv_load4_256(k_cache, head_off, lane, dims.w);
        float score     = herald_amd_gfx1200_wave32_sum(dot(q_lo, k_lo)) * scale;
        float new_max   = (t == 0u) ? score : fmax(running_max, score);
        float rescale   = (t == 0u) ? 0.0f : exp(running_max - new_max);
        float w         = exp(score - new_max);
        running_denom   = fma(running_denom, rescale, w);
        running_max     = new_max;
        float4 v_lo     = herald_kv_load4_256(v_cache, head_off, lane, dims.w);
        acc_lo          = fma(acc_lo, (float4)(rescale), (float4)(w)*v_lo);
    }

    float inv_denom     = (running_denom > 0.0f) ? (1.0f / running_denom) : 0.0f;
    __global float4* o4 = (__global float4*)out;
    o4[q4_base + lane]  = acc_lo * inv_denom;
}

/// @brief Wave32 RDNA 4 causal batched GQA attention for `head_dim == 256` (`REQ-008`, `REQ-009`, `OCL-005`).
/// @details Runs one Wave32 per `(q_head, batch_idx)` with zero LDS and zero barriers when `batch < 16`.
/// @param[out] out Output attention buffer `[batch, num_q_heads, 256]`.
/// @param[in] q Query buffer `[batch, num_q_heads, 256]`.
/// @param[in] k_cache Byte-addressed key cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] v_cache Byte-addressed value cache `[max_seq, num_kv_heads, 256]`.
/// @param[in] dims Packed `(num_q_heads, num_kv_heads, seq_len, kv_type)`.
/// @param[in] scale Attention logit scale (`1 / sqrt(256)`).
/// @param[in] qh Query head index.
/// @param[in] b Batch token index.
/// @satisfies OCL-005-09
static inline void herald_amd_gfx1200_gqa_batch_256(__global float* out, __global const float* q,
    __global const uchar* k_cache, __global const uchar* v_cache, uint4 dims, float scale, uint qh, uint b)
{
    uint lane           = (uint)get_local_id(0) & 31u;
    uint kvh            = qh / (dims.x / dims.y);
    size_t q4_base      = ((size_t)b * (size_t)dims.x + (size_t)qh) * 64u;
    size_t row_bytes    = herald_kv_bytes(dims.w, (size_t)dims.y * 256u);
    size_t kvh_byte_off = (size_t)kvh * herald_kv_bytes(dims.w, 256u);

    __global const float4* q4 = (__global const float4*)q;
    float4 q_lo               = q4[q4_base + lane];
    float4 q_hi               = q4[q4_base + 32u + lane];
    float4 acc_lo             = (float4)(0.0f);
    float4 acc_hi             = (float4)(0.0f);
    float running_max         = -FLT_MAX;
    float running_denom       = 0.0f;

    for (uint t = 0u; t < dims.z; ++t) {
        size_t head_off = (size_t)t * row_bytes + kvh_byte_off;
        float4 k_lo     = herald_kv_load4_256(k_cache, head_off, lane, dims.w);
        float4 k_hi     = herald_kv_load4_256(k_cache, head_off, lane + 32u, dims.w);
        float score     = herald_amd_gfx1200_wave32_sum(dot(q_lo, k_lo) + dot(q_hi, k_hi)) * scale;
        float new_max   = (t == 0u) ? score : fmax(running_max, score);
        float rescale   = (t == 0u) ? 0.0f : exp(running_max - new_max);
        float w         = exp(score - new_max);
        running_denom   = fma(running_denom, rescale, w);
        running_max     = new_max;
        float4 v_lo     = herald_kv_load4_256(v_cache, head_off, lane, dims.w);
        float4 v_hi     = herald_kv_load4_256(v_cache, head_off, lane + 32u, dims.w);
        acc_lo          = fma(acc_lo, (float4)(rescale), (float4)(w)*v_lo);
        acc_hi          = fma(acc_hi, (float4)(rescale), (float4)(w)*v_hi);
    }

    float inv_denom          = (running_denom > 0.0f) ? (1.0f / running_denom) : 0.0f;
    __global float4* o4      = (__global float4*)out;
    o4[q4_base + lane]       = acc_lo * inv_denom;
    o4[q4_base + 32u + lane] = acc_hi * inv_denom;
}

/// @brief Wave32 RDNA 4 causal or non-causal batched GQA attention kernel (`head_dim` 128 or 256) (`REQ-008`,
/// `REQ-009`, `REQ-021`, `OCL-005`).
/// @details Dispatched as `global = (num_q_heads * 32, batch), local = (32, 1)`. Zero LDS, zero barriers.
/// @param[out] out Output attention buffer `[batch, num_q_heads, head_dim]`.
/// @param[in] q Query buffer `[batch, num_q_heads, head_dim]`.
/// @param[in] k_cache Byte-addressed token-major key cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] v_cache Byte-addressed token-major value cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] head_dim Per-head dimension (`128` or `256`).
/// @param[in] pos_start Sequence position of batch element `0`.
/// @param[in] scale Attention scaling factor (`1 / sqrt(head_dim)`).
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @param[in] batch Active token count in this batch.
/// @param[in] causal Non-zero for causal masking; zero for bidirectional block-diffusion attention.
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_gqa_attention_batch(__global float* out, __global const float* q,
    __global const uchar* k_cache, __global const uchar* v_cache, uint num_q_heads, uint num_kv_heads, uint head_dim,
    uint pos_start, float scale, uint kv_type, uint batch, uint causal)
{
    uint qh      = (uint)get_group_id(0);
    uint b       = (uint)get_group_id(1);
    uint seq_len = (causal != 0u) ? (pos_start + b + 1u) : (pos_start + batch);
    uint4 dims   = (uint4)(num_q_heads, num_kv_heads, seq_len, kv_type);
    if (head_dim == 128u) {
        herald_amd_gfx1200_gqa_batch_128(out, q, k_cache, v_cache, dims, scale, qh, b);
        return;
    }
    herald_amd_gfx1200_gqa_batch_256(out, q, k_cache, v_cache, dims, scale, qh, b);
}

/// @brief Wave32 RDNA 4 fused Q split-interleaved, per-head RMSNorm, and partial NeoX RoPE (`OCL-005`).
/// @details Uses `ds_bpermute` reduction and a small 256-float LDS tile for NeoX half-pairing.
/// @param[out] q_out Output normalised and rotated query tensor `[batch, num_heads, head_dim]`.
/// @param[out] q_gate_out Output gate tensor `[batch, num_heads, head_dim]`.
/// @param[in] q_full Interleaved input tensor `[batch, num_heads, 2 * head_dim]`.
/// @param[in] q_norm_weight Shared per-head RMSNorm weight `[head_dim]`.
/// @param[in] num_heads Number of query heads per token.
/// @param[in] head_dim Elements per head (`<= 256`, even).
/// @param[in] pos_start Starting sequence position for token `0`.
/// @param[in] freq_base RoPE frequency base.
/// @param[in] rope_dim Leading rotated dimensions per head (even, `<= head_dim`).
/// @param[in] eps Small positive RMSNorm stability epsilon.
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_q_split_norm_rope(__global float* q_out, __global float* q_gate_out,
    __global const float* q_full, __global const float* q_norm_weight, uint num_heads, uint head_dim, uint pos_start,
    float freq_base, uint rope_dim, float eps)
{
    uint h    = (uint)get_group_id(0);
    uint t    = (uint)get_group_id(1);
    uint lane = (uint)get_local_id(0);
    if (h >= num_heads) {
        return;
    }
    size_t dst_base = ((size_t)t * (size_t)num_heads + (size_t)h) * (size_t)head_dim;
    size_t src_base = dst_base * 2u;
    __local float tmp[256];

    float sum_sq = 0.0f;
    for (uint i = lane; i < head_dim; i += 32u) {
        float qv                 = q_full[src_base + i];
        q_gate_out[dst_base + i] = q_full[src_base + head_dim + i];
        tmp[i]                   = qv;
        sum_sq                   = fma(qv, qv, sum_sq);
    }
    sum_sq        = herald_amd_gfx1200_wave32_sum(sum_sq);
    float inv_rms = rsqrt(sum_sq / (float)head_dim + eps);
    for (uint i = lane; i < head_dim; i += 32u) {
        tmp[i] = tmp[i] * inv_rms * q_norm_weight[i];
    }
    // Single Wave32 executes in lockstep; barrier ensures compiler visibility for tmp[i + half_rope].
    barrier(CLK_LOCAL_MEM_FENCE);

    uint half_rope = rope_dim >> 1;
    float pos_f    = (float)(pos_start + t);
    for (uint i = lane; i < half_rope; i += 32u) {
        float theta                     = pos_f / pow(freq_base, (float)(2u * i) / (float)rope_dim);
        float c                         = cos(theta);
        float s                         = sin(theta);
        float x0                        = tmp[i];
        float x1                        = tmp[i + half_rope];
        q_out[dst_base + i]             = x0 * c - x1 * s;
        q_out[dst_base + i + half_rope] = x0 * s + x1 * c;
    }
    for (uint i = rope_dim + lane; i < head_dim; i += 32u) {
        q_out[dst_base + i] = tmp[i];
    }
}

/// @brief Wave32 RDNA 4 dense `IQ4_XS` matrix-vector product (`REQ-019`, `OCL-005`).
/// @param[out] dst Output vector of length `rows` floats.
/// @param[in] weights Row-major `IQ4_XS` weight tensor (`rows * (cols / 256) * 136` bytes).
/// @param[in] vec Input FP32 activation vector `[cols]`.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_matvec_iq4_xs(
    __global float* dst, __global const uchar* weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l                        = (uint)get_local_id(0);
    uint ib                       = l >> 2;
    uint sub                      = (l & 3u) * 4u;
    uint bpr                      = cols / 256u;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)bpr * 136u);
    __local float lut[16];
    if (l < 16u) {
        lut[l] = (float)k_iq4_nl_lut[l];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    float acc = 0.0f;
    for (uint b = 0u; b < bpr; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 136u;
        float d                   = vload_half(0, (__global const half*)blk);
        uint sh                   = (uint)blk[2u] | ((uint)blk[3u] << 8);
        uint sl4                  = ((__global const uint*)(blk + 4u))[0];
        uint sl_byte              = (sl4 >> ((ib >> 1) * 8u)) & 0xFFu;
        int ls                    = (int)(((sl_byte >> (4u * (ib & 1u))) & 0x0Fu) | (((sh >> (2u * ib)) & 3u) << 4));
        float dl                  = d * (float)(ls - 32);
        uint q4w                  = ((__global const uint*)(blk + 8u))[l];
        uint v_off                = b * 256u + ib * 32u + sub;
        float4 vlo                = vload4(0, vec + v_off);
        float4 vhi                = vload4(0, vec + v_off + 16u);
        float4 wlo
            = (float4)(lut[q4w & 0x0Fu], lut[(q4w >> 8) & 0x0Fu], lut[(q4w >> 16) & 0x0Fu], lut[(q4w >> 24) & 0x0Fu]);
        float4 whi = (float4)(lut[(q4w >> 4) & 0x0Fu], lut[(q4w >> 12) & 0x0Fu], lut[(q4w >> 20) & 0x0Fu],
            lut[(q4w >> 28) & 0x0Fu]);
        acc        = fma(dl, dot(wlo, vlo) + dot(whi, vhi), acc);
    }
    acc = herald_amd_gfx1200_wave32_sum(acc);
    if (l == 0u) {
        dst[r] = acc;
    }
}

/// @brief Wave32 RDNA 4 small-batch (`batch <= 4`) dense `IQ4_XS` GEMM (`REQ-019`, `OCL-005`).
/// @param[out] dst Output matrix `[batch, rows]`.
/// @param[in] weights Row-major `IQ4_XS` weight tensor.
/// @param[in] mat Input matrix `[batch, cols]`.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] batch Active token count (`1..4`).
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_matmat_small_iq4_xs(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint r = (uint)get_group_id(0);
    if (r >= rows) {
        return;
    }
    uint l                        = (uint)get_local_id(0);
    uint ib                       = l >> 2;
    uint sub                      = (l & 3u) * 4u;
    uint bpr                      = cols / 256u;
    __global const uchar* row_ptr = weights + ((size_t)r * (size_t)bpr * 136u);
    __local float lut[16];
    if (l < 16u) {
        lut[l] = (float)k_iq4_nl_lut[l];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    __global const float* m0 = mat;
    __global const float* m1 = (batch > 1u) ? (mat + (size_t)cols) : mat;
    __global const float* m2 = (batch > 2u) ? (mat + (size_t)cols * 2u) : mat;
    __global const float* m3 = (batch > 3u) ? (mat + (size_t)cols * 3u) : mat;
    float a0                 = 0.0f;
    float a1                 = 0.0f;
    float a2                 = 0.0f;
    float a3                 = 0.0f;
    for (uint b = 0u; b < bpr; ++b) {
        __global const uchar* blk = row_ptr + (size_t)b * 136u;
        float d                   = vload_half(0, (__global const half*)blk);
        uint sh                   = (uint)blk[2u] | ((uint)blk[3u] << 8);
        uint sl4                  = ((__global const uint*)(blk + 4u))[0];
        uint sl_byte              = (sl4 >> ((ib >> 1) * 8u)) & 0xFFu;
        float dl   = d * (float)((int)(((sl_byte >> (4u * (ib & 1u))) & 0x0Fu) | (((sh >> (2u * ib)) & 3u) << 4)) - 32);
        uint q4w   = ((__global const uint*)(blk + 8u))[l];
        uint v_off = b * 256u + ib * 32u + sub;
        float4 wlo
            = (float4)(lut[q4w & 0x0Fu], lut[(q4w >> 8) & 0x0Fu], lut[(q4w >> 16) & 0x0Fu], lut[(q4w >> 24) & 0x0Fu]);
        float4 whi = (float4)(lut[(q4w >> 4) & 0x0Fu], lut[(q4w >> 12) & 0x0Fu], lut[(q4w >> 20) & 0x0Fu],
            lut[(q4w >> 28) & 0x0Fu]);
        a0         = fma(dl, dot(wlo, vload4(0, m0 + v_off)) + dot(whi, vload4(0, m0 + v_off + 16u)), a0);
        if (batch > 1u) {
            a1 = fma(dl, dot(wlo, vload4(0, m1 + v_off)) + dot(whi, vload4(0, m1 + v_off + 16u)), a1);
        }
        if (batch > 2u) {
            a2 = fma(dl, dot(wlo, vload4(0, m2 + v_off)) + dot(whi, vload4(0, m2 + v_off + 16u)), a2);
        }
        if (batch > 3u) {
            a3 = fma(dl, dot(wlo, vload4(0, m3 + v_off)) + dot(whi, vload4(0, m3 + v_off + 16u)), a3);
        }
    }
    a0 = herald_amd_gfx1200_wave32_sum(a0);
    a1 = (batch > 1u) ? herald_amd_gfx1200_wave32_sum(a1) : 0.0f;
    a2 = (batch > 2u) ? herald_amd_gfx1200_wave32_sum(a2) : 0.0f;
    a3 = (batch > 3u) ? herald_amd_gfx1200_wave32_sum(a3) : 0.0f;
    if (l == 0u) {
        dst[r] = a0;
        if (batch > 1u) {
            dst[(size_t)rows + (size_t)r] = a1;
        }
        if (batch > 2u) {
            dst[(size_t)rows * 2u + (size_t)r] = a2;
        }
        if (batch > 3u) {
            dst[(size_t)rows * 3u + (size_t)r] = a3;
        }
    }
}

/// @brief Native RDNA 4 `v_wmma_f32_16x16x16_f16` dense `IQ4_XS` GEMM (`REQ-019`, `OCL-005`).
/// @param[out] dst Output matrix `[batch, rows]`.
/// @param[in] weights Row-major `IQ4_XS` weight tensor.
/// @param[in] mat Input matrix `[batch, cols]`.
/// @param[in] rows Number of output rows.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] batch Number of prompt tokens.
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_matmat_wmma_iq4_xs(
    __global float* dst, __global const uchar* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint wg_r   = (uint)get_group_id(0) * 64u;
    uint wg_t   = (uint)get_group_id(1) * 64u;
    uint lid    = (uint)get_local_id(0);
    uint wid    = lid >> 5;
    uint lane   = lid & 31u;
    uint lane16 = lane & 15u;
    uint hgrp   = lane >> 4;
    uint wt     = wid >> 1;
    uint wr     = wid & 1u;
    uint bpr    = cols / 256u;
    __local half As[64][72];
    __local half Bs[64][72];
    __local float lut[16];
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    float8 acc00 = (float8)(0.0f);
    float8 acc01 = (float8)(0.0f);
    float8 acc10 = (float8)(0.0f);
    float8 acc11 = (float8)(0.0f);
    uint at      = lid >> 1;
    uint ak      = (lid & 1u) * 32u;
    uint gt      = wg_t + at;

    for (uint b = 0u; b < bpr; ++b) {
        for (uint ch = 0u; ch < 4u; ++ch) {
            uint k_base = b * 256u + ch * 64u;
            if (gt < batch) {
                __global const float* mp = mat + (size_t)gt * (size_t)cols + k_base + ak;
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    vstore4(convert_half4(vload4(i, mp)), 0, &As[at][ak + i * 4u]);
                }
            } else {
                half4 z = (half4)(0.0h);
#pragma unroll
                for (uint i = 0u; i < 8u; ++i) {
                    vstore4(z, 0, &As[at][ak + i * 4u]);
                }
            }
            herald_amd_gfx1200_dequant_tile_iq4_xs(Bs, lut, weights, wg_r, rows, bpr, b, ch, lid);
            barrier(CLK_LOCAL_MEM_FENCE);
#pragma unroll
            for (uint kk = 0u; kk < 64u; kk += 16u) {
                uint k_off = kk + hgrp * 8u;
                half8 a0   = vload8(0, &As[wt * 32u + lane16][k_off]);
                half8 a1   = vload8(0, &As[wt * 32u + 16u + lane16][k_off]);
                half8 b0   = vload8(0, &Bs[wr * 32u + lane16][k_off]);
                half8 b1   = vload8(0, &Bs[wr * 32u + 16u + lane16][k_off]);
                acc00      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b0, acc00);
                acc01      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, b1, acc01);
                acc10      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b0, acc10);
                acc11      = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, b1, acc11);
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
    }
    uint t0 = wg_t + wt * 32u + hgrp * 8u;
    uint r0 = wg_r + wr * 32u + lane16;
    herald_amd_gfx1200_store_wmma_tile(dst, acc00, t0, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc01, t0, r0 + 16u, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc10, t0 + 16u, r0, rows, batch);
    herald_amd_gfx1200_store_wmma_tile(dst, acc11, t0 + 16u, r0 + 16u, rows, batch);
}

/// @brief Cooperatively stages pre-expanded 8-bit `IQ*` lattice magnitudes into `8 kB` LDS (`OCL-005-09`).
/// @details Expands `IQ2_XXS`/`IQ2_XS`/`IQ2_S` into 8-byte magnitude entries, `IQ3_XXS`/`IQ3_S` into 4-byte
///          magnitude entries, and preserves raw `ushort` entries for `IQ1_M`.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @param[in] lid Work-item local ID within `[0, lsz)`.
/// @param[in] lsz Workgroup size.
/// @param[out] mag8 Destination LDS byte array backing `uint mag_u32[2048]`.
/// @satisfies OCL-005-27
static inline void herald_amd_gfx1200_iq_load_mag8_lds(uint qtype, uint lid, uint lsz, __local uchar* mag8)
{
    if (qtype == 22u || qtype == 17u || qtype == 16u) {
        uint cnt = (qtype == 22u) ? 1024u : ((qtype == 17u) ? 512u : 256u);
        __constant const ushort* src
            = (qtype == 22u) ? k_iq2s_codes : ((qtype == 17u) ? k_iq2xs_codes : k_iq2xxs_codes);
        for (uint i = lid; i < cnt; i += lsz) {
            uint c             = (uint)src[i];
            __local uchar* dst = mag8 + i * 8u;
            for (uint j = 0u; j < 8u; ++j) {
                uint v = (c >> (2u * j)) & 3u;
                dst[j] = (uchar)((v == 3u) ? 0u : (8u + v * 17u + (v >> 1)));
            }
        }
    } else if (qtype == 18u) {
        for (uint i = lid; i < 256u; i += lsz) {
            uint c             = (uint)k_iq3xxs_codes[i];
            __local uchar* dst = mag8 + i * 4u;
            for (uint j = 0u; j < 4u; ++j) {
                uint v = (c >> (3u * j)) & 7u;
                dst[j] = (uchar)(4u + (v << 3) + ((v == 7u) ? 2u : 0u));
            }
        }
    } else if (qtype == 21u) {
        for (uint i = lid; i < 512u; i += lsz) {
            uint c             = (uint)k_iq3s_codes[i];
            __local uchar* dst = mag8 + i * 4u;
            for (uint j = 0u; j < 4u; ++j) {
                uint v = (c >> (3u * j)) & 7u;
                dst[j] = (uchar)((v << 1) | 1u);
            }
        }
    } else if (qtype == 29u) {
        __local ushort* u16 = (__local ushort*)mag8;
        for (uint i = lid; i < 2048u; i += lsz) {
            u16[i] = k_iq1s_codes[i];
        }
    }
}

/// @brief Computes an 8-element signed dot product using XOR FP32 sign-bit masking (`OCL-005-09`).
/// @param[in] m_lo Packed unsigned 8-bit magnitudes for elements `0..3`.
/// @param[in] m_hi Packed unsigned 8-bit magnitudes for elements `4..7`.
/// @param[in] signs Eight-bit sign mask (`1` negates the corresponding element).
/// @param[in] v0 Input activation elements `0..3`.
/// @param[in] v1 Input activation elements `4..7`.
/// @return Unscaled 8-element dot product.
/// @satisfies OCL-005-27
static inline float herald_amd_gfx1200_iq_dot8_signed(uint m_lo, uint m_hi, uint signs, float4 v0, float4 v1)
{
    float4 w0 = (float4)(as_float(as_uint((float)(m_lo & 0xFFu)) ^ ((signs & 1u) << 31)),
        as_float(as_uint((float)((m_lo >> 8) & 0xFFu)) ^ ((signs & 2u) << 30)),
        as_float(as_uint((float)((m_lo >> 16) & 0xFFu)) ^ ((signs & 4u) << 29)),
        as_float(as_uint((float)(m_lo >> 24)) ^ ((signs & 8u) << 28)));
    float4 w1 = (float4)(as_float(as_uint((float)(m_hi & 0xFFu)) ^ ((signs & 16u) << 27)),
        as_float(as_uint((float)((m_hi >> 8) & 0xFFu)) ^ ((signs & 32u) << 26)),
        as_float(as_uint((float)((m_hi >> 16) & 0xFFu)) ^ ((signs & 64u) << 25)),
        as_float(as_uint((float)(m_hi >> 24)) ^ ((signs & 128u) << 24)));
    return dot(w0, v0) + dot(w1, v1);
}

/// @brief Unpacks and dots 8 contiguous `IQ*` weights using pre-expanded `8 kB` LDS magnitudes (`OCL-005-09`).
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @param[in] blk Pointer to the start of the 256-element super-block.
/// @param[in] l Lane index within `[0, 31]`.
/// @param[in] ib32 Sub-block index `l >> 2`.
/// @param[in] sub8 Group index `l & 3u`.
/// @param[in] mag_u32 Pre-expanded LDS magnitude table (`8 kB`).
/// @param[in] v0 Input activation elements `0..3`.
/// @param[in] v1 Input activation elements `4..7`.
/// @return Scaled 8-element dot product.
/// @satisfies OCL-005-27
static inline float herald_amd_gfx1200_iq_unpack_dot(uint qtype, __global const uchar* blk, uint l, uint ib32,
    uint sub8, __local const uint* mag_u32, float4 v0, float4 v1)
{
    __global const ushort* sp = (__global const ushort*)blk;
    if (qtype == 22u) {
        float d    = (float)as_half(sp[0]);
        uint sc_b  = (uint)blk[74u + ib32];
        uint sc_n  = (sub8 < 2u) ? (sc_b & 0x0Fu) : (sc_b >> 4);
        float db   = d * (0.125f + 0.25f * (float)sc_n);
        uint qh    = (uint)blk[66u + ib32];
        uint c_idx = ((uint)blk[2u + l] | ((qh << (8u - 2u * sub8)) & 0x300u)) * 2u;
        uint signs = (uint)blk[34u + l];
        return db * herald_amd_gfx1200_iq_dot8_signed(mag_u32[c_idx], mag_u32[c_idx + 1u], signs, v0, v1);
    }
    if (qtype == 18u) {
        float d    = (float)as_half(sp[0]);
        uint c01   = (uint)sp[1u + l];
        uint aux   = (uint)sp[33u + ib32 * 2u] | ((uint)sp[34u + ib32 * 2u] << 16);
        float db   = d * (0.25f + 0.5f * (float)(aux >> 28));
        uint s7    = (aux >> (7u * sub8)) & 0x7Fu;
        uint signs = s7 | (((uint)popcount(s7) & 1u) << 7);
        return db * herald_amd_gfx1200_iq_dot8_signed(mag_u32[c01 & 0xFFu], mag_u32[c01 >> 8], signs, v0, v1);
    }
    if (qtype == 21u) {
        float d    = (float)as_half(sp[0]);
        uint sc_b  = (uint)blk[106u + (ib32 >> 1)];
        uint sc_n  = ((ib32 & 1u) == 0u) ? (sc_b & 0x0Fu) : (sc_b >> 4);
        float db   = d * (float)(1u + 2u * sc_n);
        uint qh    = (uint)blk[66u + ib32];
        uint c01   = (uint)sp[1u + l];
        uint i0    = (c01 & 0xFFu) | ((qh << (8u - 2u * sub8)) & 0x100u);
        uint i1    = (c01 >> 8) | ((qh << (7u - 2u * sub8)) & 0x100u);
        uint signs = (uint)blk[74u + l];
        return db * herald_amd_gfx1200_iq_dot8_signed(mag_u32[i0], mag_u32[i1], signs, v0, v1);
    }
    if (qtype == 17u) {
        float d    = (float)as_half(sp[0]);
        uint q16   = (uint)sp[1u + l];
        uint sc_b  = (uint)blk[66u + ib32];
        uint sc_n  = (sub8 < 2u) ? (sc_b & 0x0Fu) : (sc_b >> 4);
        float db   = d * (0.125f + 0.25f * (float)sc_n);
        uint s7    = (q16 >> 9) & 0x7Fu;
        uint signs = s7 | (((uint)popcount(s7) & 1u) << 7);
        uint c_idx = (q16 & 0x1FFu) * 2u;
        return db * herald_amd_gfx1200_iq_dot8_signed(mag_u32[c_idx], mag_u32[c_idx + 1u], signs, v0, v1);
    }
    if (qtype == 16u) {
        float d    = (float)as_half(sp[0]);
        uint aux   = (uint)sp[3u + ib32 * 4u] | ((uint)sp[4u + ib32 * 4u] << 16);
        float db   = d * (0.125f + 0.25f * (float)(aux >> 28));
        uint c_idx = ((uint)blk[2u + ib32 * 8u + sub8]) * 2u;
        uint s7    = (aux >> (7u * sub8)) & 0x7Fu;
        uint signs = s7 | (((uint)popcount(s7) & 1u) << 7);
        return db * herald_amd_gfx1200_iq_dot8_signed(mag_u32[c_idx], mag_u32[c_idx + 1u], signs, v0, v1);
    }
    float4 w0;
    float4 w1;
    herald_iq_unpack_lane8_lds(qtype, blk, l, (__local const ushort*)mag_u32, &w0, &w1);
    return dot(w0, v0) + dot(w1, v1);
}

/// @brief 2-wave, 4-row/wave RDNA 4 expert-indexed sub-4-bit `IQ*` matrix-vector product (`REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/8)*64, active), local = (64, 1)`. Stages pre-expanded magnitudes in
///          `8 kB` LDS, hoists `qtype` outside the block loop on full 4-row waves, and reuses `v0`/`v1`.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] weights Contiguous 3D expert weights.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Active expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_moe_matvec_iq_sub4(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size, uint qtype)
{
    __local uint mag_u32[2048];
    uint lid  = (uint)get_local_id(0);
    uint wid  = lid >> 5;
    uint l    = lid & 31u;
    uint ib32 = l >> 2;
    uint sub8 = l & 3u;
    uint r0   = (uint)get_group_id(0) * 8u + wid * 4u;
    uint k    = (uint)get_group_id(1);
    herald_amd_gfx1200_iq_load_mag8_lds(qtype, lid, 64u, (__local uchar*)mag_u32);
    barrier(CLK_LOCAL_MEM_FENCE);
    if (r0 >= rows) {
        return;
    }
    __global const float* v     = x + (size_t)(k / x_group_size) * (size_t)cols;
    uint e                      = expert_ids[k];
    uint blk_bytes              = herald_iq_block_bytes(qtype);
    uint bpr                    = cols / 256u;
    size_t row_bytes            = (size_t)bpr * (size_t)blk_bytes;
    __global const uchar* e_ptr = weights + ((size_t)e * (size_t)rows + (size_t)r0) * row_bytes;
    uint nr                     = min(4u, rows - r0);
    float acc[4]                = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (nr == 4u) {
        if (qtype == 22u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 82u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        22u, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 18u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 98u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        18u, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 21u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 110u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        21u, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * (size_t)blk_bytes;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        qtype, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        }
    } else {
        for (uint b = 0u; b < bpr; ++b) {
            size_t boff = (size_t)b * (size_t)blk_bytes;
            uint off    = b * 256u + l * 8u;
            float4 v0   = vload4(0, v + off);
            float4 v1   = vload4(0, v + off + 4u);
            for (uint m = 0u; m < nr; ++m) {
                acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                    qtype, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
            }
        }
    }
    for (uint m = 0u; m < nr; ++m) {
        float s = herald_amd_gfx1200_wave32_sum(acc[m]);
        if (l == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)(r0 + m)] = s;
        }
    }
}

/// @brief 2-wave, 4-row/wave RDNA 4 fused expert-indexed sub-4-bit `IQ*` SwiGLU projection (`REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/8)*64, active), local = (64, 1)`. Stages pre-expanded magnitudes in
///          `8 kB` LDS, hoists `qtype` outside the block loop on full 4-row waves, and reuses `v0`/`v1`.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] gate_weights Contiguous 3D gate expert weights.
/// @param[in] up_weights Contiguous 3D up expert weights.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Active expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_moe_fused_swiglu_iq_sub4(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k, uint qtype)
{
    __local uint mag_u32[2048];
    uint lid  = (uint)get_local_id(0);
    uint wid  = lid >> 5;
    uint l    = lid & 31u;
    uint ib32 = l >> 2;
    uint sub8 = l & 3u;
    uint r0   = (uint)get_group_id(0) * 8u + wid * 4u;
    uint k    = (uint)get_group_id(1);
    herald_amd_gfx1200_iq_load_mag8_lds(qtype, lid, 64u, (__local uchar*)mag_u32);
    barrier(CLK_LOCAL_MEM_FENCE);
    if (r0 >= rows) {
        return;
    }
    __global const float* v     = x + (size_t)(k / top_k) * (size_t)cols;
    uint e                      = expert_ids[k];
    uint blk_bytes              = herald_iq_block_bytes(qtype);
    uint bpr                    = cols / 256u;
    size_t row_bytes            = (size_t)bpr * (size_t)blk_bytes;
    size_t e_off                = ((size_t)e * (size_t)rows + (size_t)r0) * row_bytes;
    __global const uchar* g_ptr = gate_weights + e_off;
    __global const uchar* u_ptr = up_weights + e_off;
    uint nr                     = min(4u, rows - r0);
    float ag[4]                 = { 0.0f, 0.0f, 0.0f, 0.0f };
    float au[4]                 = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (nr == 4u) {
        if (qtype == 22u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 82u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(22u, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(22u, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 18u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 98u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(18u, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(18u, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 21u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 110u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(21u, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(21u, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * (size_t)blk_bytes;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        }
    } else {
        for (uint b = 0u; b < bpr; ++b) {
            size_t boff = (size_t)b * (size_t)blk_bytes;
            uint off    = b * 256u + l * 8u;
            float4 v0   = vload4(0, v + off);
            float4 v1   = vload4(0, v + off + 4u);
            for (uint m = 0u; m < nr; ++m) {
                size_t mo = (size_t)m * row_bytes + boff;
                ag[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                au[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
            }
        }
    }
    for (uint m = 0u; m < nr; ++m) {
        float sg = herald_amd_gfx1200_wave32_sum(ag[m]);
        float su = herald_amd_gfx1200_wave32_sum(au[m]);
        if (l == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)(r0 + m)] = (sg / (1.0f + exp(-sg))) * su;
        }
    }
}

/// @brief 2-wave, 4-row/wave RDNA 4 tiered expert-indexed sub-4-bit `IQ*` matrix-vector product (`REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/8)*64, active), local = (64, 1)`. Stages pre-expanded magnitudes in `8 kB` LDS
///          and hoists `qtype` outside the block loop on full 4-row waves.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] weights_vram Hot VRAM expert weights.
/// @param[in] weights_host Cold host-mapped expert weights.
/// @param[in] expert_remap Maps expert index to VRAM slot (`>= 0`) or host slot (`< 0`).
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Active expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_moe_matvec_tiered_iq_sub4(__global float* dst, __global const uchar* weights_vram,
    __global const uchar* weights_host, __global const int* expert_remap, __global const float* x,
    __global const uint* expert_ids, uint rows, uint cols, uint x_group_size, uint qtype)
{
    __local uint mag_u32[2048];
    uint lid  = (uint)get_local_id(0);
    uint wid  = lid >> 5;
    uint l    = lid & 31u;
    uint ib32 = l >> 2;
    uint sub8 = l & 3u;
    uint r0   = (uint)get_group_id(0) * 8u + wid * 4u;
    uint k    = (uint)get_group_id(1);
    herald_amd_gfx1200_iq_load_mag8_lds(qtype, lid, 64u, (__local uchar*)mag_u32);
    barrier(CLK_LOCAL_MEM_FENCE);
    if (r0 >= rows) {
        return;
    }
    uint e                      = expert_ids[k];
    int slot                    = expert_remap[e];
    uint blk_bytes              = herald_iq_block_bytes(qtype);
    uint bpr                    = cols / 256u;
    size_t row_bytes            = (size_t)bpr * (size_t)blk_bytes;
    size_t e_off                = ((size_t)((slot >= 0) ? (uint)slot : e) * (size_t)rows + (size_t)r0) * row_bytes;
    __global const uchar* e_ptr = (slot >= 0) ? (weights_vram + e_off) : (weights_host + e_off);
    __global const float* v     = x + (size_t)(k / x_group_size) * (size_t)cols;
    uint nr                     = min(4u, rows - r0);
    float acc[4]                = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (nr == 4u) {
        if (qtype == 22u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 82u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        22u, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 18u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 98u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        18u, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 21u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 110u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        21u, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * (size_t)blk_bytes;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                        qtype, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        }
    } else {
        for (uint b = 0u; b < bpr; ++b) {
            size_t boff = (size_t)b * (size_t)blk_bytes;
            uint off    = b * 256u + l * 8u;
            float4 v0   = vload4(0, v + off);
            float4 v1   = vload4(0, v + off + 4u);
            for (uint m = 0u; m < nr; ++m) {
                acc[m] += herald_amd_gfx1200_iq_unpack_dot(
                    qtype, e_ptr + (size_t)m * row_bytes + boff, l, ib32, sub8, mag_u32, v0, v1);
            }
        }
    }
    for (uint m = 0u; m < nr; ++m) {
        float s = herald_amd_gfx1200_wave32_sum(acc[m]);
        if (l == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)(r0 + m)] = s;
        }
    }
}

/// @brief 2-wave, 4-row/wave RDNA 4 tiered fused sub-4-bit `IQ*` SwiGLU projection (`REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/8)*64, active), local = (64, 1)`. Stages pre-expanded magnitudes in `8 kB` LDS
///          and hoists `qtype` outside the block loop on full 4-row waves.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] gate_vram Hot VRAM gate weights.
/// @param[in] gate_host Cold host-mapped gate weights.
/// @param[in] up_vram Hot VRAM up weights.
/// @param[in] up_host Cold host-mapped up weights.
/// @param[in] expert_remap Maps expert index to VRAM slot (`>= 0`) or host slot (`< 0`).
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Active expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @satisfies OCL-005-09
__kernel void herald_amd_gfx1200_moe_fused_swiglu_tiered_iq_sub4(__global float* dst, __global const uchar* gate_vram,
    __global const uchar* gate_host, __global const uchar* up_vram, __global const uchar* up_host,
    __global const int* expert_remap, __global const float* x, __global const uint* expert_ids, uint rows, uint cols,
    uint top_k, uint qtype)
{
    __local uint mag_u32[2048];
    uint lid  = (uint)get_local_id(0);
    uint wid  = lid >> 5;
    uint l    = lid & 31u;
    uint ib32 = l >> 2;
    uint sub8 = l & 3u;
    uint r0   = (uint)get_group_id(0) * 8u + wid * 4u;
    uint k    = (uint)get_group_id(1);
    herald_amd_gfx1200_iq_load_mag8_lds(qtype, lid, 64u, (__local uchar*)mag_u32);
    barrier(CLK_LOCAL_MEM_FENCE);
    if (r0 >= rows) {
        return;
    }
    uint e                      = expert_ids[k];
    int slot                    = expert_remap[e];
    uint blk_bytes              = herald_iq_block_bytes(qtype);
    uint bpr                    = cols / 256u;
    size_t row_bytes            = (size_t)bpr * (size_t)blk_bytes;
    size_t e_off                = ((size_t)((slot >= 0) ? (uint)slot : e) * (size_t)rows + (size_t)r0) * row_bytes;
    __global const uchar* g_ptr = (slot >= 0) ? (gate_vram + e_off) : (gate_host + e_off);
    __global const uchar* u_ptr = (slot >= 0) ? (up_vram + e_off) : (up_host + e_off);
    __global const float* v     = x + (size_t)(k / top_k) * (size_t)cols;
    uint nr                     = min(4u, rows - r0);
    float ag[4]                 = { 0.0f, 0.0f, 0.0f, 0.0f };
    float au[4]                 = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (nr == 4u) {
        if (qtype == 22u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 82u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(22u, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(22u, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 18u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 98u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(18u, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(18u, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else if (qtype == 21u) {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * 110u;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(21u, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(21u, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        } else {
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * (size_t)blk_bytes;
                uint off    = b * 256u + l * 8u;
                float4 v0   = vload4(0, v + off);
                float4 v1   = vload4(0, v + off + 4u);
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    size_t mo = (size_t)m * row_bytes + boff;
                    ag[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                    au[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                }
            }
        }
    } else {
        for (uint b = 0u; b < bpr; ++b) {
            size_t boff = (size_t)b * (size_t)blk_bytes;
            uint off    = b * 256u + l * 8u;
            float4 v0   = vload4(0, v + off);
            float4 v1   = vload4(0, v + off + 4u);
            for (uint m = 0u; m < nr; ++m) {
                size_t mo = (size_t)m * row_bytes + boff;
                ag[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, g_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
                au[m] += herald_amd_gfx1200_iq_unpack_dot(qtype, u_ptr + mo, l, ib32, sub8, mag_u32, v0, v1);
            }
        }
    }
    for (uint m = 0u; m < nr; ++m) {
        float sg = herald_amd_gfx1200_wave32_sum(ag[m]);
        float su = herald_amd_gfx1200_wave32_sum(au[m]);
        if (l == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)(r0 + m)] = (sg / (1.0f + exp(-sg))) * su;
        }
    }
}

/// @brief Wave32 RDNA 4 CSR-deduplicated sub-4-bit `IQ*` fused SwiGLU projection (`REQ-019`, `OCL-005`).
/// @details Shares each decoded expert weight super-block across up to 4 active token slots per expert.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] gate_weights Contiguous 3D gate expert weights.
/// @param[in] up_weights Contiguous 3D up expert weights.
/// @param[in] x Input activation matrix `[batch, cols]`.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]`.
/// @param[in] sorted_slots CSR active slot indices `[active]`.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] top_k Active experts per token.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-10
__kernel void herald_amd_gfx1200_moe_dedup_swiglu_iq_sub4(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, uint qtype, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    __local ushort lds_codes[2048];
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid = (uint)get_local_id(0);
    herald_iq_load_codebook_lds(qtype, lid, 128u, lds_codes);
    barrier(CLK_LOCAL_MEM_FENCE);
    uint wid          = lid >> 5;
    uint l            = lid & 31u;
    uint num_r_groups = (uint)get_num_groups(0);
    uint r_per_wg     = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start      = (uint)get_group_id(0) * r_per_wg;
    uint r_end        = min(rows, r_start + r_per_wg);
    uint blk_bytes    = herald_iq_block_bytes(qtype);
    uint bpr          = cols / 256u;
    size_t row_stride = (size_t)bpr * (size_t)blk_bytes;
    size_t exp_bytes  = (size_t)rows * row_stride;
    __global const uchar* g_exp
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_exp
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        uint s1                  = (cnt > 1u) ? sorted_slots[p + 1u] : s0;
        uint s2                  = (cnt > 2u) ? sorted_slots[p + 2u] : s0;
        uint s3                  = (cnt > 3u) ? sorted_slots[p + 3u] : s0;
        __global const float* x0 = x + (size_t)(s0 / top_k) * (size_t)cols;
        __global const float* x1 = x + (size_t)(s1 / top_k) * (size_t)cols;
        __global const float* x2 = x + (size_t)(s2 / top_k) * (size_t)cols;
        __global const float* x3 = x + (size_t)(s3 / top_k) * (size_t)cols;
        for (uint r = r_start + wid; r < r_end; r += 4u) {
            __global const uchar* g_ptr = g_exp + (size_t)r * row_stride;
            __global const uchar* u_ptr = u_exp + (size_t)r * row_stride;
            float ag0 = 0.0f, au0 = 0.0f;
            float ag1 = 0.0f, au1 = 0.0f;
            float ag2 = 0.0f, au2 = 0.0f;
            float ag3 = 0.0f, au3 = 0.0f;
            for (uint b = 0u; b < bpr; ++b) {
                size_t boff = (size_t)b * (size_t)blk_bytes;
                uint off    = b * 256u + l * 8u;
                float4 gw0, gw1, uw0, uw1;
                herald_iq_unpack_lane8_lds(qtype, g_ptr + boff, l, lds_codes, &gw0, &gw1);
                herald_iq_unpack_lane8_lds(qtype, u_ptr + boff, l, lds_codes, &uw0, &uw1);
                float4 v0 = vload4(0, x0 + off);
                float4 v1 = vload4(0, x0 + off + 4u);
                ag0 += dot(gw0, v0) + dot(gw1, v1);
                au0 += dot(uw0, v0) + dot(uw1, v1);
                if (cnt > 1u) {
                    float4 u0 = vload4(0, x1 + off);
                    float4 u1 = vload4(0, x1 + off + 4u);
                    ag1 += dot(gw0, u0) + dot(gw1, u1);
                    au1 += dot(uw0, u0) + dot(uw1, u1);
                }
                if (cnt > 2u) {
                    float4 u0 = vload4(0, x2 + off);
                    float4 u1 = vload4(0, x2 + off + 4u);
                    ag2 += dot(gw0, u0) + dot(gw1, u1);
                    au2 += dot(uw0, u0) + dot(uw1, u1);
                }
                if (cnt > 3u) {
                    float4 u0 = vload4(0, x3 + off);
                    float4 u1 = vload4(0, x3 + off + 4u);
                    ag3 += dot(gw0, u0) + dot(gw1, u1);
                    au3 += dot(uw0, u0) + dot(uw1, u1);
                }
            }
            ag0 = herald_amd_gfx1200_wave32_sum(ag0);
            au0 = herald_amd_gfx1200_wave32_sum(au0);
            if (cnt > 1u) {
                ag1 = herald_amd_gfx1200_wave32_sum(ag1);
                au1 = herald_amd_gfx1200_wave32_sum(au1);
            }
            if (cnt > 2u) {
                ag2 = herald_amd_gfx1200_wave32_sum(ag2);
                au2 = herald_amd_gfx1200_wave32_sum(au2);
            }
            if (cnt > 3u) {
                ag3 = herald_amd_gfx1200_wave32_sum(ag3);
                au3 = herald_amd_gfx1200_wave32_sum(au3);
            }
            if (l == 0u) {
                dst[(size_t)s0 * (size_t)rows + (size_t)r] = (ag0 / (1.0f + exp(-ag0))) * au0;
                if (cnt > 1u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = (ag1 / (1.0f + exp(-ag1))) * au1;
                }
                if (cnt > 2u) {
                    dst[(size_t)s2 * (size_t)rows + (size_t)r] = (ag2 / (1.0f + exp(-ag2))) * au2;
                }
                if (cnt > 3u) {
                    dst[(size_t)s3 * (size_t)rows + (size_t)r] = (ag3 / (1.0f + exp(-ag3))) * au3;
                }
            }
        }
    }
}

/// @brief Wave32 RDNA 4 CSR-deduplicated sub-4-bit `IQ*` matrix-vector product (`REQ-019`, `OCL-005`).
/// @details Shares each decoded expert weight super-block across up to 4 active token slots per expert.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] weights Contiguous 3D expert weights.
/// @param[in] x Input activation matrix `[batch, cols]`.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]`.
/// @param[in] sorted_slots CSR active slot indices `[active]`.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-10
__kernel void herald_amd_gfx1200_moe_dedup_matvec_iq_sub4(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, uint qtype, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    __local ushort lds_codes[2048];
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid = (uint)get_local_id(0);
    herald_iq_load_codebook_lds(qtype, lid, 128u, lds_codes);
    barrier(CLK_LOCAL_MEM_FENCE);
    uint wid                      = lid >> 5;
    uint l                        = lid & 31u;
    uint num_r_groups             = (uint)get_num_groups(0);
    uint r_per_wg                 = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start                  = (uint)get_group_id(0) * r_per_wg;
    uint r_end                    = min(rows, r_start + r_per_wg);
    uint blk_bytes                = herald_iq_block_bytes(qtype);
    uint bpr                      = cols / 256u;
    size_t row_stride             = (size_t)bpr * (size_t)blk_bytes;
    __global const uchar* exp_ptr = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * row_stride);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        uint s1                  = (cnt > 1u) ? sorted_slots[p + 1u] : s0;
        uint s2                  = (cnt > 2u) ? sorted_slots[p + 2u] : s0;
        uint s3                  = (cnt > 3u) ? sorted_slots[p + 3u] : s0;
        __global const float* x0 = x + (size_t)(s0 / x_group_size) * (size_t)cols;
        __global const float* x1 = x + (size_t)(s1 / x_group_size) * (size_t)cols;
        __global const float* x2 = x + (size_t)(s2 / x_group_size) * (size_t)cols;
        __global const float* x3 = x + (size_t)(s3 / x_group_size) * (size_t)cols;
        for (uint r = r_start + wid; r < r_end; r += 4u) {
            __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
            float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
            for (uint b = 0u; b < bpr; ++b) {
                float4 w0, w1;
                herald_iq_unpack_lane8_lds(qtype, row_ptr + (size_t)b * (size_t)blk_bytes, l, lds_codes, &w0, &w1);
                uint off = b * 256u + l * 8u;
                a0 += dot(w0, vload4(0, x0 + off)) + dot(w1, vload4(0, x0 + off + 4u));
                if (cnt > 1u) {
                    a1 += dot(w0, vload4(0, x1 + off)) + dot(w1, vload4(0, x1 + off + 4u));
                }
                if (cnt > 2u) {
                    a2 += dot(w0, vload4(0, x2 + off)) + dot(w1, vload4(0, x2 + off + 4u));
                }
                if (cnt > 3u) {
                    a3 += dot(w0, vload4(0, x3 + off)) + dot(w1, vload4(0, x3 + off + 4u));
                }
            }
            a0 = herald_amd_gfx1200_wave32_sum(a0);
            if (cnt > 1u) {
                a1 = herald_amd_gfx1200_wave32_sum(a1);
            }
            if (cnt > 2u) {
                a2 = herald_amd_gfx1200_wave32_sum(a2);
            }
            if (cnt > 3u) {
                a3 = herald_amd_gfx1200_wave32_sum(a3);
            }
            if (l == 0u) {
                dst[(size_t)s0 * (size_t)rows + (size_t)r] = a0;
                if (cnt > 1u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = a1;
                }
                if (cnt > 2u) {
                    dst[(size_t)s2 * (size_t)rows + (size_t)r] = a2;
                }
                if (cnt > 3u) {
                    dst[(size_t)s3 * (size_t)rows + (size_t)r] = a3;
                }
            }
        }
    }
}

/// @brief Cooperatively dequantizes a `[64 rows x 64 K]` sub-4-bit `IQ*` weight tile into LDS (`OCL-005`).
/// @param[out] Bs Destination padded FP16 LDS tile `[64][72]`.
/// @param[in] lds_codes LDS-staged codebook for `qtype`.
/// @param[in] e_base Base pointer to the active expert's weight matrix.
/// @param[in] wg_r First global output row of this workgroup tile.
/// @param[in] rows Output rows per expert.
/// @param[in] bpr Super-blocks per row (`cols / 256`).
/// @param[in] blk_bytes Encoded byte size per 256-element super-block.
/// @param[in] b Super-block index.
/// @param[in] ch Sub-tile index in `[0, 4)` (`64` elements per sub-tile).
/// @param[in] lid Local work-item index in `[0, 128)`.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @satisfies OCL-005-10
static inline void herald_amd_gfx1200_dequant_tile_iq_sub4(__local half Bs[64][72], __local const ushort* lds_codes,
    __global const uchar* e_base, uint wg_r, uint rows, uint bpr, uint blk_bytes, uint b, uint ch, uint lid, uint qtype)
{
    uint lr      = lid >> 3;
    uint col_grp = lid & 7u;
    uint sub_l   = ch * 8u + col_grp;
    uint out_col = col_grp * 8u;
#pragma unroll
    for (uint rs = 0u; rs < 4u; ++rs) {
        uint row = lr + rs * 16u;
        uint gr  = wg_r + row;
        if (gr < rows) {
            float4 w0;
            float4 w1;
            __global const uchar* blk = e_base + ((size_t)gr * (size_t)bpr + (size_t)b) * (size_t)blk_bytes;
            herald_iq_unpack_lane8_lds(qtype, blk, sub_l, lds_codes, &w0, &w1);
            vstore4(convert_half4(w0), 0, &Bs[row][out_col]);
            vstore4(convert_half4(w1), 0, &Bs[row][out_col + 4u]);
        } else {
            half4 z = (half4)(0.0h);
            vstore4(z, 0, &Bs[row][out_col]);
            vstore4(z, 0, &Bs[row][out_col + 4u]);
        }
    }
}

/// @brief Expert-grouped RDNA 4 WMMA fused sub-4-bit `IQ*` SwiGLU GEMM (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] gate_weights Contiguous 3D sub-4-bit `IQ*` expert gate weights.
/// @param[in] up_weights Contiguous 3D sub-4-bit `IQ*` expert up weights.
/// @param[in] x Input activation matrix `[batch, cols]` floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] top_k Experts per token.
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @param[in] gate_host Optional cold host-mapped gate weights.
/// @param[in] up_host Optional cold host-mapped up weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-10
__kernel void herald_amd_gfx1200_moe_wmma_swiglu_iq_sub4(__global float* dst, __global const uchar* gate_weights,
    __global const uchar* up_weights, __global const float* x, __global const uint* expert_offsets,
    __global const uint* sorted_slots, uint rows, uint cols, uint top_k, uint qtype, __global const uchar* gate_host,
    __global const uchar* up_host, __global const int* expert_remap, uint tiered_mode)
{
    __local half As[32][72];
    __local half Bs[64][72];
    __local ushort lds_codes[2048];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r        = (uint)get_group_id(0) * 64u;
    uint lid         = (uint)get_local_id(0);
    uint wid         = lid >> 5;
    uint lane        = lid & 31u;
    uint lane16      = lane & 15u;
    uint hgrp        = lane >> 4;
    uint blk_bytes   = herald_iq_block_bytes(qtype);
    uint bpr         = cols / 256u;
    size_t exp_bytes = (size_t)rows * (size_t)bpr * (size_t)blk_bytes;
    __global const uchar* g_base
        = herald_amd_gfx1200_moe_expert_ptr(gate_weights, gate_host, expert_remap, tiered_mode, e, exp_bytes);
    __global const uchar* u_base
        = herald_amd_gfx1200_moe_expert_ptr(up_weights, up_host, expert_remap, tiered_mode, e, exp_bytes);

    herald_iq_load_codebook_lds(qtype, lid, 128u, lds_codes);
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / top_k;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 g0   = (float8)(0.0f);
        float8 g1   = (float8)(0.0f);
        float8 u0   = (float8)(0.0f);
        float8 u1   = (float8)(0.0f);
        bool has_t1 = (m_count > 16u);

        // 4x16 row partitioning keeps all 4 waves active even when cnt <= 16.
        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_iq_sub4(
                    Bs, lds_codes, g_base, wg_r, rows, bpr, blk_bytes, b, ch, lid, qtype);
                barrier(CLK_LOCAL_MEM_FENCE);
#pragma unroll
                for (uint kk = 0u; kk < 64u; kk += 16u) {
                    uint k_off = kk + hgrp * 8u;
                    half8 a0   = vload8(0, &As[lane16][k_off]);
                    half8 bw   = vload8(0, &Bs[wid * 16u + lane16][k_off]);
                    g0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, bw, g0);
                    if (has_t1) {
                        half8 a1 = vload8(0, &As[16u + lane16][k_off]);
                        g1       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, bw, g1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
                herald_amd_gfx1200_dequant_tile_iq_sub4(
                    Bs, lds_codes, u_base, wg_r, rows, bpr, blk_bytes, b, ch, lid, qtype);
                barrier(CLK_LOCAL_MEM_FENCE);
#pragma unroll
                for (uint kk = 0u; kk < 64u; kk += 16u) {
                    uint k_off = kk + hgrp * 8u;
                    half8 a0   = vload8(0, &As[lane16][k_off]);
                    half8 bw   = vload8(0, &Bs[wid * 16u + lane16][k_off]);
                    u0         = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, bw, u0);
                    if (has_t1) {
                        half8 a1 = vload8(0, &As[16u + lane16][k_off]);
                        u1       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, bw, u1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        uint r = wg_r + wid * 16u + lane16;
        herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g0, u0, slot_ids, hgrp * 8u, m_count, r, rows);
        if (has_t1) {
            herald_amd_gfx1200_scatter_wmma_swiglu_tile(dst, g1, u1, slot_ids, 16u + hgrp * 8u, m_count, r, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief Expert-grouped RDNA 4 WMMA sub-4-bit `IQ*` matrix multiply (`REQ-008`, `REQ-019`, `OCL-005`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] weights Contiguous 3D sub-4-bit `IQ*` expert weights.
/// @param[in] x Input activation matrix floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `256`).
/// @param[in] x_group_size Slots sharing one input row (`1` for `ffn_down`).
/// @param[in] qtype GGUF tensor quantisation type (`16, 17, 18, 21, 22, 29`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-10
__kernel void herald_amd_gfx1200_moe_wmma_iq_sub4(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, uint qtype, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    __local half As[32][72];
    __local half Bs[64][72];
    __local ushort lds_codes[2048];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r                    = (uint)get_group_id(0) * 64u;
    uint lid                     = (uint)get_local_id(0);
    uint wid                     = lid >> 5;
    uint lane                    = lid & 31u;
    uint lane16                  = lane & 15u;
    uint hgrp                    = lane >> 4;
    uint blk_bytes               = herald_iq_block_bytes(qtype);
    uint bpr                     = cols / 256u;
    __global const uchar* e_base = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * (size_t)bpr * (size_t)blk_bytes);

    herald_iq_load_codebook_lds(qtype, lid, 128u, lds_codes);
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / x_group_size;
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        float8 acc0 = (float8)(0.0f);
        float8 acc1 = (float8)(0.0f);
        bool has_t1 = (m_count > 16u);

        // 4x16 row partitioning keeps all 4 waves active even when cnt <= 16.
        for (uint b = 0u; b < bpr; ++b) {
            for (uint ch = 0u; ch < 4u; ++ch) {
                herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, b * 256u + ch * 64u);
                herald_amd_gfx1200_dequant_tile_iq_sub4(
                    Bs, lds_codes, e_base, wg_r, rows, bpr, blk_bytes, b, ch, lid, qtype);
                barrier(CLK_LOCAL_MEM_FENCE);
#pragma unroll
                for (uint kk = 0u; kk < 64u; kk += 16u) {
                    uint k_off = kk + hgrp * 8u;
                    half8 a0   = vload8(0, &As[lane16][k_off]);
                    half8 bw   = vload8(0, &Bs[wid * 16u + lane16][k_off]);
                    acc0       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, bw, acc0);
                    if (has_t1) {
                        half8 a1 = vload8(0, &As[16u + lane16][k_off]);
                        acc1     = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, bw, acc1);
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
        }
        uint r = wg_r + wid * 16u + lane16;
        herald_amd_gfx1200_scatter_wmma_tile(dst, acc0, slot_ids, hgrp * 8u, m_count, r, rows);
        if (has_t1) {
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc1, slot_ids, 16u + hgrp * 8u, m_count, r, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}

/// @brief 2-wave, 4-row/wave, 8-lane/block RDNA 4 small-block (`IQ4_NL` / `Q2_0`) MoE matvec (`REQ-019`, `OCL-005-27`).
/// @details Launch `global = (ceil(rows/8)*64, active), local = (64, 1)`. Stages only the `64 B` `IQ4_NL` LUT in LDS.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] weights Contiguous 3D expert weights.
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Active expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `32` for `IQ4_NL` or `64` for `Q2_0`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] qtype GGUF tensor quantisation type (`20 = IQ4_NL`, `42 = Q2_0`).
/// @satisfies OCL-005-27
__kernel void herald_amd_gfx1200_moe_matvec_qblock(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_ids, uint rows, uint cols, uint x_group_size, uint qtype)
{
    __local float lut[16];
    uint lid = (uint)get_local_id(0);
    uint wid = lid >> 5;
    uint l   = lid & 31u;
    uint r0  = (uint)get_group_id(0) * 8u + wid * 4u;
    uint k   = (uint)get_group_id(1);
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    if (r0 >= rows) {
        return;
    }
    uint e                      = expert_ids[k];
    uint blk_elems              = (qtype == 20u) ? 32u : 64u;
    uint nb                     = cols / blk_elems;
    size_t row_bytes            = (size_t)nb * 18u;
    __global const uchar* e_ptr = weights + ((size_t)e * (size_t)rows + (size_t)r0) * row_bytes;
    __global const float* v     = x + (size_t)(k / x_group_size) * (size_t)cols;
    uint blk_in_wave            = l >> 3;
    uint blk_lane               = l & 7u;
    uint nr                     = min(4u, rows - r0);
    float acc[4]                = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (qtype == 20u) {
        uint x_lo_off = blk_lane * 2u;
        for (uint b = blk_in_wave; b < nb; b += 4u) {
            uint base   = b * 32u + x_lo_off;
            float2 xlo  = vload2(0, v + base);
            float2 xhi  = vload2(0, v + base + 16u);
            size_t boff = (size_t)b * 18u;
            if (nr == 4u) {
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float s = lut[qw & 0x0Fu] * xlo.x + lut[(qw >> 8) & 0x0Fu] * xlo.y + lut[(qw >> 4) & 0x0Fu] * xhi.x
                        + lut[(qw >> 12) & 0x0Fu] * xhi.y;
                    acc[m] = fma(d, s, acc[m]);
                }
            } else {
                for (uint m = 0u; m < nr; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float s = lut[qw & 0x0Fu] * xlo.x + lut[(qw >> 8) & 0x0Fu] * xlo.y + lut[(qw >> 4) & 0x0Fu] * xhi.x
                        + lut[(qw >> 12) & 0x0Fu] * xhi.y;
                    acc[m] = fma(d, s, acc[m]);
                }
            }
        }
    } else {
        uint x_off = blk_lane * 8u;
        for (uint b = blk_in_wave; b < nb; b += 4u) {
            uint base   = b * 64u + x_off;
            float4 x0   = vload4(0, v + base);
            float4 x1   = vload4(0, v + base + 4u);
            float sum_x = (x0.x + x0.y + x0.z + x0.w) + (x1.x + x1.y + x1.z + x1.w);
            size_t boff = (size_t)b * 18u;
            if (nr == 4u) {
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float4 w0 = (float4)((float)(qw & 3u), (float)((qw >> 2) & 3u), (float)((qw >> 4) & 3u),
                        (float)((qw >> 6) & 3u));
                    float4 w1 = (float4)((float)((qw >> 8) & 3u), (float)((qw >> 10) & 3u), (float)((qw >> 12) & 3u),
                        (float)((qw >> 14) & 3u));
                    acc[m]    = fma(d, dot(w0, x0) + dot(w1, x1) - sum_x, acc[m]);
                }
            } else {
                for (uint m = 0u; m < nr; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float4 w0 = (float4)((float)(qw & 3u), (float)((qw >> 2) & 3u), (float)((qw >> 4) & 3u),
                        (float)((qw >> 6) & 3u));
                    float4 w1 = (float4)((float)((qw >> 8) & 3u), (float)((qw >> 10) & 3u), (float)((qw >> 12) & 3u),
                        (float)((qw >> 14) & 3u));
                    acc[m]    = fma(d, dot(w0, x0) + dot(w1, x1) - sum_x, acc[m]);
                }
            }
        }
    }
    for (uint m = 0u; m < nr; ++m) {
        float s = herald_amd_gfx1200_wave32_sum(acc[m]);
        if (l == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)(r0 + m)] = s;
        }
    }
}

/// @brief 2-wave, 4-row/wave, 8-lane/block RDNA 4 tiered small-block (`IQ4_NL` / `Q2_0`) MoE matvec (`REQ-019`,
/// `OCL-005-27`).
/// @details Launch `global = (ceil(rows/8)*64, active), local = (64, 1)`. Stages only the `64 B` `IQ4_NL` LUT in LDS.
/// @param[out] dst Output buffer `[active * rows]`.
/// @param[in] weights_vram Hot VRAM expert weights.
/// @param[in] weights_host Cold host-mapped expert weights.
/// @param[in] expert_remap Maps expert index to VRAM slot (`>= 0`) or host slot (`< 0`).
/// @param[in] x Input activation buffer.
/// @param[in] expert_ids Active expert indices.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `32` for `IQ4_NL` or `64` for `Q2_0`).
/// @param[in] x_group_size Number of consecutive slots sharing one input slice.
/// @param[in] qtype GGUF tensor quantisation type (`20 = IQ4_NL`, `42 = Q2_0`).
/// @satisfies OCL-005-27
__kernel void herald_amd_gfx1200_moe_matvec_tiered_qblock(__global float* dst, __global const uchar* weights_vram,
    __global const uchar* weights_host, __global const int* expert_remap, __global const float* x,
    __global const uint* expert_ids, uint rows, uint cols, uint x_group_size, uint qtype)
{
    __local float lut[16];
    uint lid = (uint)get_local_id(0);
    uint wid = lid >> 5;
    uint l   = lid & 31u;
    uint r0  = (uint)get_group_id(0) * 8u + wid * 4u;
    uint k   = (uint)get_group_id(1);
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    if (r0 >= rows) {
        return;
    }
    uint e                      = expert_ids[k];
    int slot                    = expert_remap[e];
    uint blk_elems              = (qtype == 20u) ? 32u : 64u;
    uint nb                     = cols / blk_elems;
    size_t row_bytes            = (size_t)nb * 18u;
    size_t e_off                = ((size_t)((slot >= 0) ? (uint)slot : e) * (size_t)rows + (size_t)r0) * row_bytes;
    __global const uchar* e_ptr = (slot >= 0) ? (weights_vram + e_off) : (weights_host + e_off);
    __global const float* v     = x + (size_t)(k / x_group_size) * (size_t)cols;
    uint blk_in_wave            = l >> 3;
    uint blk_lane               = l & 7u;
    uint nr                     = min(4u, rows - r0);
    float acc[4]                = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (qtype == 20u) {
        uint x_lo_off = blk_lane * 2u;
        for (uint b = blk_in_wave; b < nb; b += 4u) {
            uint base   = b * 32u + x_lo_off;
            float2 xlo  = vload2(0, v + base);
            float2 xhi  = vload2(0, v + base + 16u);
            size_t boff = (size_t)b * 18u;
            if (nr == 4u) {
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float s = lut[qw & 0x0Fu] * xlo.x + lut[(qw >> 8) & 0x0Fu] * xlo.y + lut[(qw >> 4) & 0x0Fu] * xhi.x
                        + lut[(qw >> 12) & 0x0Fu] * xhi.y;
                    acc[m] = fma(d, s, acc[m]);
                }
            } else {
                for (uint m = 0u; m < nr; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float s = lut[qw & 0x0Fu] * xlo.x + lut[(qw >> 8) & 0x0Fu] * xlo.y + lut[(qw >> 4) & 0x0Fu] * xhi.x
                        + lut[(qw >> 12) & 0x0Fu] * xhi.y;
                    acc[m] = fma(d, s, acc[m]);
                }
            }
        }
    } else {
        uint x_off = blk_lane * 8u;
        for (uint b = blk_in_wave; b < nb; b += 4u) {
            uint base   = b * 64u + x_off;
            float4 x0   = vload4(0, v + base);
            float4 x1   = vload4(0, v + base + 4u);
            float sum_x = (x0.x + x0.y + x0.z + x0.w) + (x1.x + x1.y + x1.z + x1.w);
            size_t boff = (size_t)b * 18u;
            if (nr == 4u) {
#pragma unroll
                for (uint m = 0u; m < 4u; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float4 w0 = (float4)((float)(qw & 3u), (float)((qw >> 2) & 3u), (float)((qw >> 4) & 3u),
                        (float)((qw >> 6) & 3u));
                    float4 w1 = (float4)((float)((qw >> 8) & 3u), (float)((qw >> 10) & 3u), (float)((qw >> 12) & 3u),
                        (float)((qw >> 14) & 3u));
                    acc[m]    = fma(d, dot(w0, x0) + dot(w1, x1) - sum_x, acc[m]);
                }
            } else {
                for (uint m = 0u; m < nr; ++m) {
                    __global const ushort* sp = (__global const ushort*)(e_ptr + (size_t)m * row_bytes + boff);
                    float d                   = (float)as_half(sp[0]);
                    uint qw                   = (uint)sp[1u + blk_lane];
                    float4 w0 = (float4)((float)(qw & 3u), (float)((qw >> 2) & 3u), (float)((qw >> 4) & 3u),
                        (float)((qw >> 6) & 3u));
                    float4 w1 = (float4)((float)((qw >> 8) & 3u), (float)((qw >> 10) & 3u), (float)((qw >> 12) & 3u),
                        (float)((qw >> 14) & 3u));
                    acc[m]    = fma(d, dot(w0, x0) + dot(w1, x1) - sum_x, acc[m]);
                }
            }
        }
    }
    for (uint m = 0u; m < nr; ++m) {
        float s = herald_amd_gfx1200_wave32_sum(acc[m]);
        if (l == 0u) {
            dst[(size_t)k * (size_t)rows + (size_t)(r0 + m)] = s;
        }
    }
}

/// @brief Dequantises one `64x64` small-block (`IQ4_NL` / `Q2_0`) tile into LDS (`OCL-005-27`).
/// @param[out] Bs Shared FP16 tile `[64][72]`.
/// @param[in] lut Shared FP32 `IQ4_NL` codebook (`16` entries).
/// @param[in] e_base Base byte pointer for the active expert matrix.
/// @param[in] wg_r Starting output row of the workgroup.
/// @param[in] rows Total output rows per expert.
/// @param[in] row_bytes Encoded byte stride per row.
/// @param[in] tile 64-column tile index.
/// @param[in] lid Workgroup thread index (`0..127`).
/// @param[in] qtype GGUF tensor quantisation type (`20 = IQ4_NL`, `42 = Q2_0`).
/// @satisfies OCL-005-27
static inline void herald_amd_gfx1200_dequant_tile_qblock(__local half Bs[64][72], __local const float lut[16],
    __global const uchar* e_base, uint wg_r, uint rows, size_t row_bytes, uint tile, uint lid, uint qtype)
{
    uint r_loc    = lid >> 1;
    uint col_half = lid & 1u;
    uint r        = wg_r + r_loc;
    uint c_base   = col_half * 32u;
    if (r >= rows) {
        for (uint j = 0u; j < 32u; ++j) {
            Bs[r_loc][c_base + j] = (half)0.0f;
        }
        return;
    }
    __global const uchar* row_ptr = e_base + (size_t)r * row_bytes;
    if (qtype == 20u) {
        __global const uchar* blk = row_ptr + (size_t)(tile * 2u + col_half) * 18u;
        float d                   = vload_half(0, (__global const half*)blk);
        for (uint j = 0u; j < 16u; ++j) {
            uchar q                     = blk[2u + j];
            Bs[r_loc][c_base + j]       = (half)(d * lut[q & 0x0Fu]);
            Bs[r_loc][c_base + j + 16u] = (half)(d * lut[q >> 4]);
        }
        return;
    }
    __global const uchar* blk = row_ptr + (size_t)tile * 18u;
    float d                   = vload_half(0, (__global const half*)blk);
    uint q_base               = 2u + col_half * 8u;
    for (uint k = 0u; k < 8u; ++k) {
        uint bq                 = (uint)blk[q_base + k];
        uint dst_col            = c_base + k * 4u;
        Bs[r_loc][dst_col + 0u] = (half)(d * (float)((int)(bq & 0x03u) - 1));
        Bs[r_loc][dst_col + 1u] = (half)(d * (float)((int)((bq >> 2) & 0x03u) - 1));
        Bs[r_loc][dst_col + 2u] = (half)(d * (float)((int)((bq >> 4) & 0x03u) - 1));
        Bs[r_loc][dst_col + 3u] = (half)(d * (float)((int)((bq >> 6) & 0x03u) - 1));
    }
}

/// @brief 4-wave RDNA 4 CSR-deduplicated small-block (`IQ4_NL` / `Q2_0`) MoE matvec (`OCL-005-27`, `OCL-005-28`).
/// @details Shares decoded weights across up to 4 active token slots per expert.
/// @param[out] dst Output buffer `[active_count * rows]` floats.
/// @param[in] weights Resident VRAM expert weights.
/// @param[in] x Input activation matrix floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `32` for `IQ4_NL` or `64` for `Q2_0`).
/// @param[in] x_group_size Slots sharing one input row (`1` for `ffn_down`).
/// @param[in] qtype GGUF tensor quantisation type (`20 = IQ4_NL`, `42 = Q2_0`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-27
__kernel void herald_amd_gfx1200_moe_dedup_matvec_qblock(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, uint qtype, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    __local float lut[16];
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    if (start == end) {
        return;
    }
    uint lid = (uint)get_local_id(0);
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    uint wid                      = lid >> 5;
    uint l                        = lid & 31u;
    uint num_r_groups             = (uint)get_num_groups(0);
    uint r_per_wg                 = ((rows + num_r_groups - 1u) / num_r_groups + 3u) & ~3u;
    uint r_start                  = (uint)get_group_id(0) * r_per_wg;
    uint r_end                    = min(rows, r_start + r_per_wg);
    uint blk_elems                = (qtype == 20u) ? 32u : 64u;
    size_t row_stride             = (size_t)(cols / blk_elems) * 18u;
    __global const uchar* exp_ptr = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * row_stride);

    for (uint p = start; p < end; p += 4u) {
        uint cnt                 = min(4u, end - p);
        uint s0                  = sorted_slots[p];
        uint s1                  = (cnt > 1u) ? sorted_slots[p + 1u] : s0;
        uint s2                  = (cnt > 2u) ? sorted_slots[p + 2u] : s0;
        uint s3                  = (cnt > 3u) ? sorted_slots[p + 3u] : s0;
        __global const float* x0 = x + (size_t)(s0 / x_group_size) * (size_t)cols;
        __global const float* x1 = x + (size_t)(s1 / x_group_size) * (size_t)cols;
        __global const float* x2 = x + (size_t)(s2 / x_group_size) * (size_t)cols;
        __global const float* x3 = x + (size_t)(s3 / x_group_size) * (size_t)cols;
        for (uint r = r_start + wid; r < r_end; r += 4u) {
            __global const uchar* row_ptr = exp_ptr + (size_t)r * row_stride;
            float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
            if (qtype == 20u) {
                uint nb     = cols / 32u;
                uint q_byte = l & 15u;
                uint shift  = (l >= 16u) ? 4u : 0u;
                for (uint b = 0u; b < nb; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 18u;
                    float w = vload_half(0, (__global const half*)blk) * lut[((uint)blk[2u + q_byte] >> shift) & 0x0Fu];
                    uint off = b * 32u + l;
                    a0       = fma(w, x0[off], a0);
                    if (cnt > 1u) {
                        a1 = fma(w, x1[off], a1);
                    }
                    if (cnt > 2u) {
                        a2 = fma(w, x2[off], a2);
                    }
                    if (cnt > 3u) {
                        a3 = fma(w, x3[off], a3);
                    }
                }
            } else {
                uint nb  = cols / 64u;
                uint bi0 = l >> 2;
                uint sh0 = (l & 3u) * 2u;
                uint bi1 = (l + 32u) >> 2;
                uint sh1 = ((l + 32u) & 3u) * 2u;
                for (uint b = 0u; b < nb; ++b) {
                    __global const uchar* blk = row_ptr + (size_t)b * 18u;
                    float d                   = vload_half(0, (__global const half*)blk);
                    float w0                  = d * (float)((int)(((uint)blk[2u + bi0] >> sh0) & 0x03u) - 1);
                    float w1                  = d * (float)((int)(((uint)blk[2u + bi1] >> sh1) & 0x03u) - 1);
                    uint off                  = b * 64u + l;
                    a0                        = fma(w0, x0[off], fma(w1, x0[off + 32u], a0));
                    if (cnt > 1u) {
                        a1 = fma(w0, x1[off], fma(w1, x1[off + 32u], a1));
                    }
                    if (cnt > 2u) {
                        a2 = fma(w0, x2[off], fma(w1, x2[off + 32u], a2));
                    }
                    if (cnt > 3u) {
                        a3 = fma(w0, x3[off], fma(w1, x3[off + 32u], a3));
                    }
                }
            }
            a0 = herald_amd_gfx1200_wave32_sum(a0);
            if (cnt > 1u) {
                a1 = herald_amd_gfx1200_wave32_sum(a1);
            }
            if (cnt > 2u) {
                a2 = herald_amd_gfx1200_wave32_sum(a2);
            }
            if (cnt > 3u) {
                a3 = herald_amd_gfx1200_wave32_sum(a3);
            }
            if (l == 0u) {
                dst[(size_t)s0 * (size_t)rows + (size_t)r] = a0;
                if (cnt > 1u) {
                    dst[(size_t)s1 * (size_t)rows + (size_t)r] = a1;
                }
                if (cnt > 2u) {
                    dst[(size_t)s2 * (size_t)rows + (size_t)r] = a2;
                }
                if (cnt > 3u) {
                    dst[(size_t)s3 * (size_t)rows + (size_t)r] = a3;
                }
            }
        }
    }
}

/// @brief Expert-grouped RDNA 4 WMMA small-block (`IQ4_NL` / `Q2_0`) matrix multiply (`OCL-005-27`).
/// @details Launch `global = (ceil(rows/64)*128, num_experts), local = (128, 1)`. Requires `cols % 64 == 0`.
/// @param[out] dst Output buffer `[active_count, rows]` floats.
/// @param[in] weights Contiguous 3D small-block expert weights.
/// @param[in] x Input activation matrix floats.
/// @param[in] expert_offsets CSR offsets `[num_experts + 1]` uint.
/// @param[in] sorted_slots CSR active slot indices `[active_count]` uint.
/// @param[in] rows Output rows per expert.
/// @param[in] cols Inner dimension (multiple of `64`).
/// @param[in] x_group_size Slots sharing one input row (`1` for `ffn_down`).
/// @param[in] qtype GGUF tensor quantisation type (`20 = IQ4_NL`, `42 = Q2_0`).
/// @param[in] weights_host Optional cold host-mapped expert weights.
/// @param[in] expert_remap Optional `int32_t[num_experts]` hot/cold slot remap.
/// @param[in] tiered_mode Non-zero when `expert_remap` is active.
/// @satisfies OCL-005-27
__kernel void herald_amd_gfx1200_moe_wmma_qblock(__global float* dst, __global const uchar* weights,
    __global const float* x, __global const uint* expert_offsets, __global const uint* sorted_slots, uint rows,
    uint cols, uint x_group_size, uint qtype, __global const uchar* weights_host, __global const int* expert_remap,
    uint tiered_mode)
{
    __local half As[32][72];
    __local half Bs[64][72];
    __local float lut[16];
    __local uint slot_ids[32];
    __local uint x_tok_ids[32];
    uint e     = (uint)get_group_id(1);
    uint start = expert_offsets[e];
    uint end   = expert_offsets[e + 1u];
    uint cnt   = end - start;
    if (cnt == 0u) {
        return;
    }
    uint wg_r                    = (uint)get_group_id(0) * 64u;
    uint lid                     = (uint)get_local_id(0);
    uint wid                     = lid >> 5;
    uint lane                    = lid & 31u;
    uint lane16                  = lane & 15u;
    uint hgrp                    = lane >> 4;
    uint blk_elems               = (qtype == 20u) ? 32u : 64u;
    size_t row_bytes             = (size_t)(cols / blk_elems) * 18u;
    uint tiles                   = cols / 64u;
    __global const uchar* e_base = herald_amd_gfx1200_moe_expert_ptr(
        weights, weights_host, expert_remap, tiered_mode, e, (size_t)rows * row_bytes);
    if (lid < 16u) {
        lut[lid] = (float)k_iq4_nl_lut[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint t_tile = 0u; t_tile < cnt; t_tile += 32u) {
        uint m_count = min(32u, cnt - t_tile);
        if (lid < m_count) {
            uint slot      = sorted_slots[start + t_tile + lid];
            slot_ids[lid]  = slot;
            x_tok_ids[lid] = slot / x_group_size;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        float8 acc0 = (float8)(0.0f);
        float8 acc1 = (float8)(0.0f);
        bool has_t1 = (m_count > 16u);
        for (uint tile = 0u; tile < tiles; ++tile) {
            herald_amd_gfx1200_load_grouped_x_tile(As, x, x_tok_ids, lid, m_count, cols, tile * 64u);
            herald_amd_gfx1200_dequant_tile_qblock(Bs, lut, e_base, wg_r, rows, row_bytes, tile, lid, qtype);
            barrier(CLK_LOCAL_MEM_FENCE);
#pragma unroll
            for (uint kk = 0u; kk < 64u; kk += 16u) {
                uint k_off = kk + hgrp * 8u;
                half8 a0   = vload8(0, &As[lane16][k_off]);
                half8 bw   = vload8(0, &Bs[wid * 16u + lane16][k_off]);
                acc0       = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a0, bw, acc0);
                if (has_t1) {
                    half8 a1 = vload8(0, &As[16u + lane16][k_off]);
                    acc1     = __builtin_amdgcn_wmma_f32_16x16x16_f16_w32_gfx12(a1, bw, acc1);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        uint r = wg_r + wid * 16u + lane16;
        herald_amd_gfx1200_scatter_wmma_tile(dst, acc0, slot_ids, hgrp * 8u, m_count, r, rows);
        if (has_t1) {
            herald_amd_gfx1200_scatter_wmma_tile(dst, acc1, slot_ids, 16u + hgrp * 8u, m_count, r, rows);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
}
