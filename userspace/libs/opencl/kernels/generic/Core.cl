/// @file
/// @brief Portable generic OpenCL C 1.2 core elementwise, norm, RoPE, KV-cache, GQA, and argmax kernels (`REQ-007`,
/// `REQ-008`, `REQ-009`, `REQ-010`, `REQ-011`, `OCL-002`, `OCL-005`).

/// @brief Computes elementwise addition `dst[i] = a[i] + b[i]` (`REQ-008`, `OCL-002`).
/// @details Dispatched as a 1D NDRange with `global_work_size >= count` and driver-chosen local size.
///          Out-of-range work-items exit immediately via the bounds guard.
/// @param[out] dst Output buffer of length `count` floats.
/// @param[in] a First input buffer of length `count` floats.
/// @param[in] b Second input buffer of length `count` floats.
/// @param[in] count Number of float elements to add.
/// @satisfies OCL-002-04
__kernel void herald_add(__global float* dst, __global const float* a, __global const float* b, uint count)
{
    uint i = (uint)get_global_id(0);
    if (i < count) {
        dst[i] = a[i] + b[i];
    }
}

/// @brief Applies weighted RMS normalisation across a single vector (`REQ-008`, `REQ-009`, `OCL-002`).
/// @details Computes `dst[i] = x[i] * rsqrt(mean(x^2) + eps) * weight[i]`. Launch as a
///          single workgroup of `256` work-items (`global=256, local=256`). Uses 256-float LDS
///          (`shared[256]`) and a power-of-two tree reduction (`offset = 128..1`).
/// @param[out] dst Output buffer of length `count` floats (can alias `x`).
/// @param[in] x Input activation vector of length `count` floats.
/// @param[in] weight Per-element scale vector of length `count` floats.
/// @param[in] count Vector dimension (number of floats).
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @satisfies OCL-002-04
__kernel void herald_rms_norm(
    __global float* dst, __global const float* x, __global const float* weight, uint count, float eps)
{
    uint lid = (uint)get_local_id(0);
    // Outermost-scope LDS required by OpenCL C 1.2 for portable compilation.
    __local float shared[256];

    float sum_sq = 0.0f;
    for (uint i = lid; i < count; i += 256u) {
        float v = x[i];
        sum_sq  = fma(v, v, sum_sq);
    }
    shared[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 128u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            shared[lid] += shared[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    // shared[0] holds the total sum of squares across all 256 lanes after the final barrier.
    float inv_rms = 1.0f / sqrt(shared[0] / (float)count + eps);
    for (uint i = lid; i < count; i += 256u) {
        dst[i] = x[i] * inv_rms * weight[i];
    }
}

/// @brief Computes SwiGLU elementwise activation `dst[i] = silu(gate[i]) * up[i]` (`REQ-008`, `REQ-009`, `OCL-002`).
/// @details Dispatched as a 1D NDRange with `global_work_size >= count` and driver-chosen local size.
///          Uses `silu(g) = g / (1 + exp(-g))`.
/// @param[out] dst Output buffer of length `count` floats.
/// @param[in] gate Gate projection buffer of length `count` floats.
/// @param[in] up Up projection buffer of length `count` floats.
/// @param[in] count Number of float elements to process.
/// @satisfies OCL-002-04
__kernel void herald_silu_mul(__global float* dst, __global const float* gate, __global const float* up, uint count)
{
    uint i = (uint)get_global_id(0);
    if (i < count) {
        float g    = gate[i];
        float silu = g / (1.0f + exp(-g));
        dst[i]     = silu * up[i];
    }
}

/// @brief Computes numerically stable softmax over a single vector (`REQ-008`, `OCL-002`).
/// @details Uses two-pass max-shifted exponentiation: first finds `max(x)` via a 64-lane tree
///          reduction, then writes `exp(x[i] - max_val)`, reduces the sum, and scales by `1 / sum`.
///          Launch as `global=64, local=64`.
/// @param[out] dst Output probability vector of length `count` floats (can alias `x`).
/// @param[in] x Input logit vector of length `count` floats.
/// @param[in] count Number of elements in the vector.
/// @satisfies OCL-002-04
__kernel void herald_softmax(__global float* dst, __global const float* x, uint count)
{
    uint lid = (uint)get_local_id(0);
    __local float shared[64];

    float local_max = -FLT_MAX;
    for (uint i = lid; i < count; i += 64u) {
        float v = x[i];
        if (v > local_max) {
            local_max = v;
        }
    }
    shared[lid] = local_max;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 32u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            float other = shared[lid + offset];
            if (other > shared[lid]) {
                shared[lid] = other;
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float max_val = shared[0];
    // Prevent slower lanes from reading shared[0] after faster lanes overwrite it with partial sums.
    barrier(CLK_LOCAL_MEM_FENCE);

    float local_sum = 0.0f;
    for (uint i = lid; i < count; i += 64u) {
        float e = exp(x[i] - max_val);
        dst[i]  = e;
        local_sum += e;
    }
    shared[lid] = local_sum;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 32u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            shared[lid] += shared[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float inv_sum = 1.0f / shared[0];
    for (uint i = lid; i < count; i += 64u) {
        dst[i] *= inv_sum;
    }
}

/// @brief Applies partial Rotary Position Embedding (RoPE) for a single token (`REQ-008`, `REQ-009`, `OCL-002`).
/// @details Uses half-split NeoX pairing `(idx, idx + rotary_dim / 2)` for dimensions in
///          `[0, rotary_dim)` and copies `[rotary_dim, head_dim)` unchanged (`Qwen3.5-4B` partial RoPE).
///          Dispatched as a 1D NDRange of `num_heads * (head_dim - rotary_dim / 2)` work-items.
/// @param[out] dst Output tensor of shape `[num_heads, head_dim]` floats.
/// @param[in] src Input tensor of shape `[num_heads, head_dim]` floats.
/// @param[in] num_heads Number of attention heads.
/// @param[in] head_dim Elements per head.
/// @param[in] rotary_dim Even number of rotated elements per head (`<= head_dim`).
/// @param[in] position Zero-based token sequence position.
/// @param[in] theta_base RoPE frequency base (for example, `10000000.0f` for Qwen3.5).
/// @satisfies OCL-002-04
__kernel void herald_rope(__global float* dst, __global const float* src, uint num_heads, uint head_dim,
    uint rotary_dim, uint position, float theta_base)
{
    uint gid      = (uint)get_global_id(0);
    uint half_rot = rotary_dim / 2u;
    uint stride   = head_dim - half_rot;
    uint total    = num_heads * stride;
    if (gid >= total) {
        return;
    }
    uint h           = gid / stride;
    uint idx         = gid % stride;
    uint head_offset = h * head_dim;
    if (idx < half_rot) {
        float exp_val                     = (float)(2u * idx) / (float)rotary_dim;
        float angle                       = (float)position / pow(theta_base, exp_val);
        float cos_a                       = cos(angle);
        float sin_a                       = sin(angle);
        float x0                          = src[head_offset + idx];
        float x1                          = src[head_offset + half_rot + idx];
        dst[head_offset + idx]            = x0 * cos_a - x1 * sin_a;
        dst[head_offset + half_rot + idx] = x0 * sin_a + x1 * cos_a;
    } else {
        // Non-rotary tail dimensions pass through untouched.
        uint d               = rotary_dim + (idx - half_rot);
        dst[head_offset + d] = src[head_offset + d];
    }
}

/// @brief Appends one token's K and V vectors into the KV cache at `position` (`REQ-009`, `OCL-002`).
/// @details Writes `k_src[0..kv_dim)` and `v_src[0..kv_dim)` into row `position` of the token-major
///          caches `[max_seq, kv_dim]`. Dispatched as a 1D NDRange of `kv_dim` work-items.
/// @param[out] k_cache Token-major key cache buffer `[max_seq, kv_dim]`.
/// @param[out] v_cache Token-major value cache buffer `[max_seq, kv_dim]`.
/// @param[in] k_src Current token key vector of length `kv_dim` floats.
/// @param[in] v_src Current token value vector of length `kv_dim` floats.
/// @param[in] position Zero-based slot index to populate in the KV cache.
/// @param[in] kv_dim Total key/value dimension (`num_kv_heads * head_dim`).
/// @satisfies OCL-002-04
__kernel void herald_kv_cache_append(__global float* k_cache, __global float* v_cache, __global const float* k_src,
    __global const float* v_src, uint position, uint kv_dim)
{
    uint i = (uint)get_global_id(0);
    if (i < kv_dim) {
        size_t offset   = (size_t)position * (size_t)kv_dim + (size_t)i;
        k_cache[offset] = k_src[i];
        v_cache[offset] = v_src[i];
    }
}

/// @brief Appends one token's K and V vectors into a quantized active KV cache (`REQ-009`, `OCL-002`).
/// @details Uses strictly OpenCL C 1.2 core `vstore_half_rte`. For `kv_type == 1 (F16)`, dispatch
///          `kv_dim` work-items. For `kv_type == 2 (Q8_0)` or `3 (Q4_0)`, dispatch `kv_dim / 32`
///          work-items (one work-item per 32-element block; requires `kv_dim % 32 == 0`).
/// @param[out] k_cache Byte-addressed destination key cache buffer.
/// @param[out] v_cache Byte-addressed destination value cache buffer.
/// @param[in] k_src Source key vector of length `kv_dim` floats.
/// @param[in] v_src Source value vector of length `kv_dim` floats.
/// @param[in] position Zero-based slot index to populate in the KV cache.
/// @param[in] kv_dim Total key/value dimension (`num_kv_heads * head_dim`).
/// @param[in] kv_type Active KV cache storage format (`1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @satisfies OCL-002-04
__kernel void herald_kv_cache_append_quant(__global uchar* k_cache, __global uchar* v_cache,
    __global const float* k_src, __global const float* v_src, uint position, uint kv_dim, uint kv_type)
{
    uint gid         = (uint)get_global_id(0);
    size_t row_bytes = herald_kv_bytes(kv_type, (size_t)kv_dim);
    size_t row_off   = (size_t)position * row_bytes;

    if (kv_type == 1u) {
        if (gid < kv_dim) {
            vstore_half_rte(k_src[gid], (size_t)gid, (__global half*)(k_cache + row_off));
            vstore_half_rte(v_src[gid], (size_t)gid, (__global half*)(v_cache + row_off));
        }
        return;
    }

    uint num_blocks = kv_dim >> 5;
    if (gid >= num_blocks) {
        return;
    }
    uint base = gid << 5;
    if (kv_type == 2u) {
        __global uchar* kb = k_cache + row_off + (size_t)gid * 34u;
        __global uchar* vb = v_cache + row_off + (size_t)gid * 34u;
        float k_amax       = 0.0f;
        float v_amax       = 0.0f;
        for (uint i = 0u; i < 32u; ++i) {
            k_amax = fmax(k_amax, fabs(k_src[base + i]));
            v_amax = fmax(v_amax, fabs(v_src[base + i]));
        }
        float kd  = k_amax / 127.0f;
        float vd  = v_amax / 127.0f;
        float kid = (kd != 0.0f) ? (1.0f / kd) : 0.0f;
        float vid = (vd != 0.0f) ? (1.0f / vd) : 0.0f;
        vstore_half_rte(kd, 0, (__global half*)kb);
        vstore_half_rte(vd, 0, (__global half*)vb);
        for (uint i = 0u; i < 32u; ++i) {
            float kq   = clamp(round(k_src[base + i] * kid), -127.0f, 127.0f);
            float vq   = clamp(round(v_src[base + i] * vid), -127.0f, 127.0f);
            kb[2u + i] = (uchar)((char)((int)kq));
            vb[2u + i] = (uchar)((char)((int)vq));
        }
        return;
    }

    // Q4_0: d = max_val / -8.0f matching GGML quantize_row_q4_0_ref and gguf::quantizeQ40.
    __global uchar* kb = k_cache + row_off + (size_t)gid * 18u;
    __global uchar* vb = v_cache + row_off + (size_t)gid * 18u;
    float k_amax       = 0.0f;
    float k_maxv       = 0.0f;
    float v_amax       = 0.0f;
    float v_maxv       = 0.0f;
    for (uint i = 0u; i < 32u; ++i) {
        float kv = k_src[base + i];
        float vv = v_src[base + i];
        if (fabs(kv) > k_amax) {
            k_amax = fabs(kv);
            k_maxv = kv;
        }
        if (fabs(vv) > v_amax) {
            v_amax = fabs(vv);
            v_maxv = vv;
        }
    }
    float kd  = k_maxv / -8.0f;
    float vd  = v_maxv / -8.0f;
    float kid = (kd != 0.0f) ? (1.0f / kd) : 0.0f;
    float vid = (vd != 0.0f) ? (1.0f / vd) : 0.0f;
    vstore_half_rte(kd, 0, (__global half*)kb);
    vstore_half_rte(vd, 0, (__global half*)vb);
    for (uint i = 0u; i < 16u; ++i) {
        uchar k0   = (uchar)((int)clamp(k_src[base + i] * kid + 8.5f, 0.0f, 15.0f));
        uchar k1   = (uchar)((int)clamp(k_src[base + i + 16u] * kid + 8.5f, 0.0f, 15.0f));
        uchar v0   = (uchar)((int)clamp(v_src[base + i] * vid + 8.5f, 0.0f, 15.0f));
        uchar v1   = (uchar)((int)clamp(v_src[base + i + 16u] * vid + 8.5f, 0.0f, 15.0f));
        kb[2u + i] = (uchar)(k0 | (k1 << 4));
        vb[2u + i] = (uchar)(v0 | (v1 << 4));
    }
}

/// @brief Computes single-token grouped-query attention (GQA) via online softmax (`REQ-009`, `OCL-002`).
/// @details One 64-lane workgroup handles one query head (`global = num_q_heads * 64, local = 64`).
///          Maintains running `(max, denom, acc)` in a single pass over `t = 0..seq_len-1` without
///          materializing attention score buffers. Supports `F32`, `F16`, `Q8_0`, and `Q4_0` active
///          KV caches via `herald_kv_load4_256` and `herald_kv_load_elem`.
/// @param[out] out Output tensor of shape `[num_q_heads, head_dim]` floats.
/// @param[in] q Query tensor of shape `[num_q_heads, head_dim]` floats.
/// @param[in] k_cache Byte-addressed token-major key cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] v_cache Byte-addressed token-major value cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] head_dim Dimension of each attention head.
/// @param[in] seq_len Number of cached tokens to attend over (`>= 1`).
/// @param[in] scale Attention scaling factor (typically `1 / sqrt(head_dim)`).
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @satisfies OCL-002-04
__kernel void herald_gqa_attention(__global float* out, __global const float* q, __global const uchar* k_cache,
    __global const uchar* v_cache, uint num_q_heads, uint num_kv_heads, uint head_dim, uint seq_len, float scale,
    uint kv_type)
{
    uint qh = (uint)get_group_id(0);
    if (qh >= num_q_heads) {
        return;
    }
    uint lid            = (uint)get_local_id(0);
    uint group_size     = num_q_heads / num_kv_heads;
    uint kvh            = qh / group_size;
    uint q_base         = qh * head_dim;
    size_t row_bytes    = herald_kv_bytes(kv_type, (size_t)num_kv_heads * (size_t)head_dim);
    size_t head_bytes   = herald_kv_bytes(kv_type, (size_t)head_dim);
    size_t kvh_byte_off = (size_t)kvh * head_bytes;

    __local float shared_dot[64];

    if (head_dim == 256u) {
        __global const float4* q4 = (__global const float4*)q;
        uint q4_base              = q_base >> 2;

        // 64 lanes * float4 == 256 elements: entire Q and output accumulator stay in registers.
        float4 q_reg        = q4[q4_base + lid];
        float4 acc_reg      = (float4)(0.0f);
        float running_max   = -FLT_MAX;
        float running_denom = 0.0f;

        for (uint t = 0u; t < seq_len; ++t) {
            size_t head_off = (size_t)t * row_bytes + kvh_byte_off;
            float4 k_vec    = herald_kv_load4_256(k_cache, head_off, lid, kv_type);
            shared_dot[lid] = dot(q_reg, k_vec);
            barrier(CLK_LOCAL_MEM_FENCE);

            if (lid < 32u) {
                shared_dot[lid] += shared_dot[lid + 32u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 16u) {
                shared_dot[lid] += shared_dot[lid + 16u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 8u) {
                shared_dot[lid] += shared_dot[lid + 8u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 4u) {
                shared_dot[lid] += shared_dot[lid + 4u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 2u) {
                shared_dot[lid] += shared_dot[lid + 2u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);

            // Online softmax rescaling avoids overflow and eliminates a second pass over the KV cache.
            float score   = (shared_dot[0] + shared_dot[1]) * scale;
            float new_max = (t == 0u) ? score : fmax(running_max, score);
            float rescale = (t == 0u) ? 0.0f : exp(running_max - new_max);
            float w       = exp(score - new_max);
            running_denom = fma(running_denom, rescale, w);
            running_max   = new_max;

            float4 v_vec = herald_kv_load4_256(v_cache, head_off, lid, kv_type);
            acc_reg      = fma(acc_reg, (float4)(rescale), (float4)(w)*v_vec);
            // Guard shared_dot[] before the next token iteration overwrites it.
            barrier(CLK_LOCAL_MEM_FENCE);
        }

        ((__global float4*)out)[q4_base + lid] = acc_reg * (1.0f / running_denom);
        return;
    }

    if (head_dim <= 512u) {
        float q_reg[8];
        float acc_reg[8];
        for (uint k = 0u; k < 8u; ++k) {
            uint d     = lid + k * 64u;
            q_reg[k]   = (d < head_dim) ? q[q_base + d] : 0.0f;
            acc_reg[k] = 0.0f;
        }

        float running_max   = -FLT_MAX;
        float running_denom = 0.0f;

        for (uint t = 0u; t < seq_len; ++t) {
            size_t head_off = (size_t)t * row_bytes + kvh_byte_off;
            float partial   = 0.0f;
            for (uint k = 0u; k < 8u; ++k) {
                uint d = lid + k * 64u;
                if (d < head_dim) {
                    partial += q_reg[k] * herald_kv_load_elem(k_cache, head_off, d, kv_type);
                }
            }
            shared_dot[lid] = partial;
            barrier(CLK_LOCAL_MEM_FENCE);

            for (uint offset = 32u; offset > 0u; offset >>= 1) {
                if (lid < offset) {
                    shared_dot[lid] += shared_dot[lid + offset];
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }

            float score   = shared_dot[0] * scale;
            float new_max = (t == 0u) ? score : fmax(running_max, score);
            float rescale = (t == 0u) ? 0.0f : exp(running_max - new_max);
            float w       = exp(score - new_max);
            running_denom = running_denom * rescale + w;
            running_max   = new_max;

            for (uint k = 0u; k < 8u; ++k) {
                uint d = lid + k * 64u;
                if (d < head_dim) {
                    acc_reg[k] = acc_reg[k] * rescale + w * herald_kv_load_elem(v_cache, head_off, d, kv_type);
                }
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }

        float inv_denom = 1.0f / running_denom;
        for (uint k = 0u; k < 8u; ++k) {
            uint d = lid + k * 64u;
            if (d < head_dim) {
                out[q_base + d] = acc_reg[k] * inv_denom;
            }
        }
        return;
    }

    // Fallback for head_dim > 512 using workgroup-parallel reduction over global output buffer.
    for (uint d = lid; d < head_dim; d += 64u) {
        out[q_base + d] = 0.0f;
    }
    float running_max   = -FLT_MAX;
    float running_denom = 0.0f;
    for (uint t = 0u; t < seq_len; ++t) {
        size_t head_off = (size_t)t * row_bytes + kvh_byte_off;
        float partial   = 0.0f;
        for (uint d = lid; d < head_dim; d += 64u) {
            partial += q[q_base + d] * herald_kv_load_elem(k_cache, head_off, d, kv_type);
        }
        shared_dot[lid] = partial;
        barrier(CLK_LOCAL_MEM_FENCE);

        for (uint offset = 32u; offset > 0u; offset >>= 1) {
            if (lid < offset) {
                shared_dot[lid] += shared_dot[lid + offset];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }

        float score   = shared_dot[0] * scale;
        float new_max = (t == 0u) ? score : fmax(running_max, score);
        float rescale = (t == 0u) ? 0.0f : exp(running_max - new_max);
        float w       = exp(score - new_max);
        running_denom = running_denom * rescale + w;
        running_max   = new_max;

        for (uint d = lid; d < head_dim; d += 64u) {
            out[q_base + d] = out[q_base + d] * rescale + w * herald_kv_load_elem(v_cache, head_off, d, kv_type);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float inv_denom = 1.0f / running_denom;
    for (uint d = lid; d < head_dim; d += 64u) {
        out[q_base + d] *= inv_denom;
    }
}

/// @brief Stage 1 of two-stage deterministic argmax reduction over vocabulary logits (`REQ-009`, `OCL-002`).
/// @details Uses a grid-stride scan per 256-lane workgroup (`local = 256`, up to `64` groups).
///          Ties break deterministically toward the **lowest** token index so greedy decoding matches
///          the CPU oracle verbatim.
/// @param[out] out_vals Per-workgroup maximum logit values (`num_groups` floats).
/// @param[out] out_ids Per-workgroup winning token indices (`num_groups` uints).
/// @param[in] x Input logit vector of length `count` floats.
/// @param[in] count Number of logits (vocabulary size).
/// @satisfies OCL-002-04
__kernel void herald_argmax_stage1(
    __global float* out_vals, __global uint* out_ids, __global const float* x, uint count)
{
    uint gid     = (uint)get_group_id(0);
    uint lid     = (uint)get_local_id(0);
    uint stride  = (uint)get_num_groups(0) * 256u;
    float best_v = -FLT_MAX;
    uint best_i  = 0u;
    for (uint i = gid * 256u + lid; i < count; i += stride) {
        float v = x[i];
        // Deterministic lowest-index tie-break matches CPU greedy sampling.
        if (v > best_v || (v == best_v && i < best_i)) {
            best_v = v;
            best_i = i;
        }
    }
    __local float sv[256];
    __local uint si[256];
    sv[lid] = best_v;
    si[lid] = best_i;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint o = 128u; o > 0u; o >>= 1) {
        if (lid < o) {
            if (sv[lid + o] > sv[lid] || (sv[lid + o] == sv[lid] && si[lid + o] < si[lid])) {
                sv[lid] = sv[lid + o];
                si[lid] = si[lid + o];
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid == 0u) {
        out_vals[gid] = sv[0];
        out_ids[gid]  = si[0];
    }
}

/// @brief Stage 2 final single-workgroup reduction for on-device argmax (`REQ-009`, `OCL-002`).
/// @details Launch as `global = 64, local = 64` with `stage1_count <= 64`. Preserves
///          lowest-index deterministic tie-breaking across all stage-1 winners.
/// @param[out] out_val Single-element buffer receiving the global maximum logit.
/// @param[out] out_idx Single-element buffer receiving the winning token index.
/// @param[in] stage1_vals Per-workgroup maximum values from `herald_argmax_stage1`.
/// @param[in] stage1_ids Per-workgroup winning indices from `herald_argmax_stage1`.
/// @param[in] stage1_count Number of valid entries in `stage1_vals`/`stage1_ids` (`<= 64`).
/// @satisfies OCL-002-04
__kernel void herald_argmax_stage2(__global float* out_val, __global uint* out_idx, __global const float* stage1_vals,
    __global const uint* stage1_ids, uint stage1_count)
{
    uint lid = (uint)get_local_id(0);
    __local float sv[64];
    __local uint si[64];
    float v  = (lid < stage1_count) ? stage1_vals[lid] : -FLT_MAX;
    uint idx = (lid < stage1_count) ? stage1_ids[lid] : 0u;
    sv[lid]  = v;
    si[lid]  = idx;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint o = 32u; o > 0u; o >>= 1) {
        if (lid < o) {
            if (sv[lid + o] > sv[lid] || (sv[lid + o] == sv[lid] && si[lid + o] < si[lid])) {
                sv[lid] = sv[lid + o];
                si[lid] = si[lid + o];
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid == 0u) {
        out_val[0] = sv[0];
        out_idx[0] = si[0];
    }
}

/// @brief Stage 1 batched per-row argmax reduction over contiguous logits (`REQ-009`, `REQ-021`, `OCL-002`).
/// @details Launch as `global = (num_groups * 256, chunk), local = (256, 1)`.
/// @param[out] out_vals Per-(row, group) maximum logit values (`chunk * num_groups` floats).
/// @param[out] out_ids Per-(row, group) winning token indices (`chunk * num_groups` uints).
/// @param[in] x Contiguous input logit matrix `[batch, count]` floats.
/// @param[in] count Number of logits per token row.
/// @param[in] slot_offset First token row offset in `x`.
/// @satisfies OCL-002-08
__kernel void herald_argmax_batch_stage1(
    __global float* out_vals, __global uint* out_ids, __global const float* x, uint count, uint slot_offset)
{
    uint gid                 = (uint)get_group_id(0);
    uint b                   = (uint)get_group_id(1);
    uint lid                 = (uint)get_local_id(0);
    uint num_groups          = (uint)get_num_groups(0);
    uint stride              = num_groups * 256u;
    __global const float* xb = x + ((size_t)slot_offset + (size_t)b) * (size_t)count;
    float best_v             = -FLT_MAX;
    uint best_i              = 0u;
    for (uint i = gid * 256u + lid; i < count; i += stride) {
        float v = xb[i];
        if (v > best_v || (v == best_v && i < best_i)) {
            best_v = v;
            best_i = i;
        }
    }
    __local float sv[256];
    __local uint si[256];
    sv[lid] = best_v;
    si[lid] = best_i;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint o = 128u; o > 0u; o >>= 1) {
        if (lid < o) {
            if (sv[lid + o] > sv[lid] || (sv[lid + o] == sv[lid] && si[lid + o] < si[lid])) {
                sv[lid] = sv[lid + o];
                si[lid] = si[lid + o];
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid == 0u) {
        size_t out_off    = (size_t)b * (size_t)num_groups + (size_t)gid;
        out_vals[out_off] = sv[0];
        out_ids[out_off]  = si[0];
    }
}

/// @brief Stage 2 batched final argmax reduction (`REQ-009`, `REQ-021`, `OCL-002`).
/// @details Launch as `global = (64, chunk), local = (64, 1)` with `stage1_count <= 64`.
/// @param[out] out_val Output per-row maximum logits (`batch` floats).
/// @param[out] out_idx Output per-row winning token indices (`batch` uints).
/// @param[in] stage1_vals Stage-1 candidate maximum values (`chunk * stage1_count` floats).
/// @param[in] stage1_ids Stage-1 candidate winning indices (`chunk * stage1_count` uints).
/// @param[in] stage1_count Number of stage-1 workgroups per row (`<= 64`).
/// @param[in] slot_offset First destination row index in `out_val`/`out_idx`.
/// @satisfies OCL-002-08
__kernel void herald_argmax_batch_stage2(__global float* out_val, __global uint* out_idx,
    __global const float* stage1_vals, __global const uint* stage1_ids, uint stage1_count, uint slot_offset)
{
    uint b   = (uint)get_group_id(1);
    uint lid = (uint)get_local_id(0);
    size_t s = (size_t)b * (size_t)stage1_count;
    __local float sv[64];
    __local uint si[64];
    sv[lid] = (lid < stage1_count) ? stage1_vals[s + lid] : -FLT_MAX;
    si[lid] = (lid < stage1_count) ? stage1_ids[s + lid] : 0u;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint o = 32u; o > 0u; o >>= 1) {
        if (lid < o) {
            if (sv[lid + o] > sv[lid] || (sv[lid + o] == sv[lid] && si[lid + o] < si[lid])) {
                sv[lid] = sv[lid + o];
                si[lid] = si[lid + o];
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid == 0u) {
        size_t dst_idx   = (size_t)slot_offset + (size_t)b;
        out_val[dst_idx] = sv[0];
        out_idx[dst_idx] = si[0];
    }
}

/// @brief Compacts logits within `margin` of the global maximum for host-side sampling (`REQ-009`, `OCL-002`).
/// @details Uses OpenCL C 1.2 `atomic_inc` (`§6.12.11`) to append `(value, token_id)` pairs into a
///          small host-read buffer, avoiding a full-vocab PCIe readback during nucleus/top-K sampling.
///          Caller must zero-initialise `out_count` before dispatch. Dispatched as 1D `count` work-items.
/// @param[out] out_vals Compacted candidate logit buffer of capacity `max_out`.
/// @param[out] out_ids Compacted candidate token ID buffer of capacity `max_out`.
/// @param[in,out] out_count Atomic counter tracking total qualifying candidates (can exceed `max_out`).
/// @param[in] x Full logit vector of length `count` floats.
/// @param[in] max_val_buf Single-element buffer holding `max(x)` from `herald_argmax_stage2`.
/// @param[in] count Number of logits (vocabulary size).
/// @param[in] margin Non-negative window below `max(x)` to retain.
/// @param[in] max_out Maximum number of entries written to `out_vals`/`out_ids`.
/// @satisfies OCL-002-08
__kernel void herald_filter_logits_above(__global float* out_vals, __global uint* out_ids, __global uint* out_count,
    __global const float* x, __global const float* max_val_buf, uint count, float margin, uint max_out)
{
    uint i = (uint)get_global_id(0);
    if (i >= count) {
        return;
    }
    float thresh = max_val_buf[0] - margin;
    float v      = x[i];
    if (v >= thresh) {
        // OpenCL C 1.2 §6.12.11 atomic_inc: bounds-guard writes while letting host detect overflow via out_count.
        uint slot = atomic_inc(out_count);
        if (slot < max_out) {
            out_vals[slot] = v;
            out_ids[slot]  = i;
        }
    }
}

/// @brief Deterministic descending comparison for `(value, index)` top-K selection (`REQ-009`, `REQ-019`, `OCL-002`).
/// @details Non-NaN values always outrank NaN; larger values win; equal values prefer the smaller index.
/// @param[in] av First candidate value.
/// @param[in] ai First candidate token index.
/// @param[in] bv Second candidate value.
/// @param[in] bi Second candidate token index.
/// @return `true` when `(av, ai)` ranks strictly ahead of `(bv, bi)`.
/// @satisfies OCL-002-08
static inline bool herald_topk_better(float av, uint ai, float bv, uint bi)
{
    if (ai == 0xFFFFFFFFu || bi == 0xFFFFFFFFu) {
        return ai != 0xFFFFFFFFu;
    }
    if (av != bv) {
        bool an = isnan(av);
        bool bn = isnan(bv);
        if (an || bn) {
            return !an && bn;
        }
        return av > bv;
    }
    return ai < bi;
}

/// @brief Sorts 512 `(value, index)` pairs in local memory in descending order (`REQ-009`, `REQ-019`, `OCL-002`).
/// @details Executed collaboratively by a 256-work-item workgroup using a bitonic sorting network
///          ported from `smolServe` (`bitonic_sort_512_desc`). Requires OpenCL C 1.2 local barriers only.
/// @param[in,out] s_val Local float array of length 512.
/// @param[in,out] s_idx Local uint array of length 512.
/// @satisfies OCL-002-08
static inline void herald_bitonic_sort_512_desc(__local float* s_val, __local uint* s_idx)
{
    uint lid = (uint)get_local_id(0);
    for (uint size = 2u; size <= 512u; size <<= 1) {
        for (uint stride = size >> 1; stride > 0u; stride >>= 1) {
            barrier(CLK_LOCAL_MEM_FENCE);
            uint mask     = stride - 1u;
            uint i0       = ((lid & ~mask) << 1) | (lid & mask);
            uint i1       = i0 | stride;
            bool dir_desc = ((i0 & size) == 0u);
            float v0      = s_val[i0];
            uint idx0     = s_idx[i0];
            float v1      = s_val[i1];
            uint idx1     = s_idx[i1];
            if (!(v0 == v1 && idx0 == idx1)) {
                bool first_better = herald_topk_better(v0, idx0, v1, idx1);
                if (dir_desc ? !first_better : first_better) {
                    s_val[i0] = v1;
                    s_idx[i0] = idx1;
                    s_val[i1] = v0;
                    s_idx[i1] = idx0;
                }
            }
        }
    }
    barrier(CLK_LOCAL_MEM_FENCE);
}

/// @brief Applies repetition and presence penalties in-place to logits for unique `seen_ids` (`REQ-009`, `REQ-019`,
/// `OCL-002`).
/// @details Dispatched as 1D NDRange covering `seen_count` unique global token IDs. Skips IDs outside
///          `[token_offset, token_offset + vocab_count)` so tensor-parallel shards update only owned rows.
/// @param[in,out] logits Logit vector of length `vocab_count` modified in-place.
/// @param[in] vocab_count Number of logits in this buffer/shard.
/// @param[in] seen_ids Unique global token IDs already generated.
/// @param[in] seen_count Number of entries in `seen_ids`.
/// @param[in] rep_penalty Positive multiplicative repetition penalty (`1.0` disables).
/// @param[in] presence_penalty Additive presence penalty (`0.0` disables).
/// @param[in] apply_rep Non-zero when `|rep_penalty - 1.0| > 1e-6`.
/// @param[in] token_offset Global token index corresponding to `logits[0]`.
/// @satisfies OCL-002-08
__kernel void herald_apply_token_penalties(__global float* logits, uint vocab_count, __global const uint* seen_ids,
    uint seen_count, float rep_penalty, float presence_penalty, uint apply_rep, uint token_offset)
{
    uint idx = (uint)get_global_id(0);
    if (idx >= seen_count) {
        return;
    }
    uint tok = seen_ids[idx];
    if (tok < token_offset) {
        return;
    }
    uint local_idx = tok - token_offset;
    if (local_idx >= vocab_count) {
        return;
    }
    float v = logits[local_idx];
    if (apply_rep != 0u) {
        v = (v > 0.0f) ? (v / rep_penalty) : (v * rep_penalty);
    }
    if (presence_penalty != 0.0f) {
        v -= presence_penalty;
    }
    logits[local_idx] = v;
}

/// @brief Stage 1 multi-workgroup bitonic top-K selection over a logit vector (`REQ-009`, `REQ-019`, `OCL-002`).
/// @details Launch with `local = 256` and `global = num_groups * 256` (`1 <= k <= 256`).
///          Each workgroup maintains the running top `k` candidates in `sv[0..k)` while streaming
///          256-element tiles into `sv[256..512)`, writing descending `(val, id)` pairs to
///          `out_vals[gid * k + tid]` and `out_ids[gid * k + tid]`.
/// @param[out] out_vals Per-workgroup top-K values (`num_groups * k` floats).
/// @param[out] out_ids Per-workgroup top-K indices (`num_groups * k` uints).
/// @param[in] x Input logit vector (`count` floats).
/// @param[in] count Number of elements in `x`.
/// @param[in] k Number of top elements to retain per group (`1 <= k <= 256`).
/// @satisfies OCL-002-08
__kernel void herald_topk_stage1(
    __global float* out_vals, __global uint* out_ids, __global const float* x, uint count, uint k)
{
    __local float sv[512];
    __local uint si[512];
    __local uint s_any;
    uint gid        = (uint)get_group_id(0);
    uint lid        = (uint)get_local_id(0);
    uint num_groups = (uint)get_num_groups(0);
    uint tile_step  = num_groups * 256u;

    uint i0        = gid * 256u + lid;
    uint i1        = tile_step + i0;
    sv[lid]        = (i0 < count) ? x[i0] : -INFINITY;
    si[lid]        = (i0 < count) ? i0 : 0xFFFFFFFFu;
    sv[256u + lid] = (i1 < count) ? x[i1] : -INFINITY;
    si[256u + lid] = (i1 < count) ? i1 : 0xFFFFFFFFu;
    herald_bitonic_sort_512_desc(sv, si);

    float thresh   = sv[k - 1u];
    uint thresh_id = si[k - 1u];
    for (uint base = 2u * tile_step + gid * 256u; base < count; base += tile_step) {
        uint idx = base + lid;
        float tv = (idx < count) ? x[idx] : -INFINITY;
        uint ti  = (idx < count) ? idx : 0xFFFFFFFFu;
        if (lid == 0u) {
            s_any = 0u;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        if (herald_topk_better(tv, ti, thresh, thresh_id)) {
            s_any = 1u;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        uint any = s_any;
        barrier(CLK_LOCAL_MEM_FENCE);
        if (any == 0u) {
            continue;
        }
        if (lid >= k) {
            sv[lid] = -INFINITY;
            si[lid] = 0xFFFFFFFFu;
        }
        sv[256u + lid] = tv;
        si[256u + lid] = ti;
        herald_bitonic_sort_512_desc(sv, si);
        thresh    = sv[k - 1u];
        thresh_id = si[k - 1u];
    }

    if (lid < k) {
        uint out_off      = gid * k + lid;
        out_vals[out_off] = sv[lid];
        out_ids[out_off]  = si[lid];
    }
}

/// @brief Stage 1 batched threshold-gated bitonic top-K selection (`REQ-009`, `REQ-021`, `OCL-002`).
/// @details Launch as `global = (num_groups * 256, chunk), local = (256, 1)` (`1 <= k <= 256`).
/// @param[out] out_vals Per-(row, group) top-K values (`chunk * num_groups * k` floats).
/// @param[out] out_ids Per-(row, group) top-K indices (`chunk * num_groups * k` uints).
/// @param[in] x Contiguous input logit matrix `[batch, count]` floats.
/// @param[in] count Number of logits per token row.
/// @param[in] k Number of top elements to retain per group (`1 <= k <= 256`).
/// @param[in] slot_offset First token row offset in `x`.
/// @satisfies OCL-002-08
__kernel void herald_topk_batch_stage1(
    __global float* out_vals, __global uint* out_ids, __global const float* x, uint count, uint k, uint slot_offset)
{
    __local float sv[512];
    __local uint si[512];
    __local uint s_any;
    uint gid                 = (uint)get_group_id(0);
    uint b                   = (uint)get_group_id(1);
    uint lid                 = (uint)get_local_id(0);
    uint num_groups          = (uint)get_num_groups(0);
    uint tile_step           = num_groups * 256u;
    __global const float* xb = x + ((size_t)slot_offset + (size_t)b) * (size_t)count;

    uint i0        = gid * 256u + lid;
    uint i1        = tile_step + i0;
    sv[lid]        = (i0 < count) ? xb[i0] : -INFINITY;
    si[lid]        = (i0 < count) ? i0 : 0xFFFFFFFFu;
    sv[256u + lid] = (i1 < count) ? xb[i1] : -INFINITY;
    si[256u + lid] = (i1 < count) ? i1 : 0xFFFFFFFFu;
    herald_bitonic_sort_512_desc(sv, si);

    float thresh   = sv[k - 1u];
    uint thresh_id = si[k - 1u];
    for (uint base = 2u * tile_step + gid * 256u; base < count; base += tile_step) {
        uint idx = base + lid;
        float tv = (idx < count) ? xb[idx] : -INFINITY;
        uint ti  = (idx < count) ? idx : 0xFFFFFFFFu;
        if (lid == 0u) {
            s_any = 0u;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        if (herald_topk_better(tv, ti, thresh, thresh_id)) {
            s_any = 1u;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        uint any = s_any;
        barrier(CLK_LOCAL_MEM_FENCE);
        if (any == 0u) {
            continue;
        }
        if (lid >= k) {
            sv[lid] = -INFINITY;
            si[lid] = 0xFFFFFFFFu;
        }
        sv[256u + lid] = tv;
        si[256u + lid] = ti;
        herald_bitonic_sort_512_desc(sv, si);
        thresh    = sv[k - 1u];
        thresh_id = si[k - 1u];
    }

    if (lid < k) {
        size_t out_off    = ((size_t)b * (size_t)num_groups + (size_t)gid) * (size_t)k + (size_t)lid;
        out_vals[out_off] = sv[lid];
        out_ids[out_off]  = si[lid];
    }
}

/// @brief Stage 2 single-workgroup bitonic top-K reduction (`REQ-009`, `REQ-019`, `OCL-002`).
/// @details Launch as `global = 256, local = 256` with `1 <= k <= 256`. Reduces
///          `stage1_count` candidate pairs from `herald_topk_stage1` into the exact global
///          descending top `k`.
/// @param[out] out_vals Output top-K logit values (`k` floats).
/// @param[out] out_ids Output top-K token indices (`k` uints).
/// @param[in] stage1_vals Stage-1 candidate values (`stage1_count` floats).
/// @param[in] stage1_ids Stage-1 candidate indices (`stage1_count` uints).
/// @param[in] stage1_count Number of stage-1 candidates (`num_groups * k`).
/// @param[in] k Number of final top elements to emit (`1 <= k <= 256`).
/// @satisfies OCL-002-08
__kernel void herald_topk_stage2(__global float* out_vals, __global uint* out_ids, __global const float* stage1_vals,
    __global const uint* stage1_ids, uint stage1_count, uint k)
{
    __local float sv[512];
    __local uint si[512];
    uint lid = (uint)get_local_id(0);

    sv[lid] = (lid < stage1_count) ? stage1_vals[lid] : -INFINITY;
    si[lid] = (lid < stage1_count) ? stage1_ids[lid] : 0xFFFFFFFFu;
    uint i1 = 256u + lid;
    sv[i1]  = (i1 < stage1_count) ? stage1_vals[i1] : -INFINITY;
    si[i1]  = (i1 < stage1_count) ? stage1_ids[i1] : 0xFFFFFFFFu;
    herald_bitonic_sort_512_desc(sv, si);

    for (uint base = 512u; base < stage1_count; base += 256u) {
        if (lid >= k) {
            sv[lid] = -INFINITY;
            si[lid] = 0xFFFFFFFFu;
        }
        uint idx       = base + lid;
        sv[256u + lid] = (idx < stage1_count) ? stage1_vals[idx] : -INFINITY;
        si[256u + lid] = (idx < stage1_count) ? stage1_ids[idx] : 0xFFFFFFFFu;
        herald_bitonic_sort_512_desc(sv, si);
    }

    if (lid < k) {
        out_vals[lid] = sv[lid];
        out_ids[lid]  = si[lid];
    }
}

/// @brief Stage 2 batched bitonic top-K reduction (`REQ-009`, `REQ-021`, `OCL-002`).
/// @details Launch as `global = (256, chunk), local = (256, 1)` with `1 <= k <= 256`.
/// @param[out] out_vals Output per-row top-K values (`batch * k` floats).
/// @param[out] out_ids Output per-row top-K indices (`batch * k` uints).
/// @param[in] stage1_vals Stage-1 candidate values (`chunk * stage1_count` floats).
/// @param[in] stage1_ids Stage-1 candidate indices (`chunk * stage1_count` uints).
/// @param[in] stage1_count Number of stage-1 candidates per row (`num_groups * k`).
/// @param[in] k Number of final top elements to emit per row (`1 <= k <= 256`).
/// @param[in] slot_offset First destination row index in `out_vals`/`out_ids`.
/// @satisfies OCL-002-08
__kernel void herald_topk_batch_stage2(__global float* out_vals, __global uint* out_ids,
    __global const float* stage1_vals, __global const uint* stage1_ids, uint stage1_count, uint k, uint slot_offset)
{
    __local float sv[512];
    __local uint si[512];
    uint b                     = (uint)get_group_id(1);
    uint lid                   = (uint)get_local_id(0);
    __global const float* s1vb = stage1_vals + (size_t)b * (size_t)stage1_count;
    __global const uint* s1ib  = stage1_ids + (size_t)b * (size_t)stage1_count;

    sv[lid] = (lid < stage1_count) ? s1vb[lid] : -INFINITY;
    si[lid] = (lid < stage1_count) ? s1ib[lid] : 0xFFFFFFFFu;
    uint i1 = 256u + lid;
    sv[i1]  = (i1 < stage1_count) ? s1vb[i1] : -INFINITY;
    si[i1]  = (i1 < stage1_count) ? s1ib[i1] : 0xFFFFFFFFu;
    herald_bitonic_sort_512_desc(sv, si);

    for (uint base = 512u; base < stage1_count; base += 256u) {
        if (lid >= k) {
            sv[lid] = -INFINITY;
            si[lid] = 0xFFFFFFFFu;
        }
        uint idx       = base + lid;
        sv[256u + lid] = (idx < stage1_count) ? s1vb[idx] : -INFINITY;
        si[256u + lid] = (idx < stage1_count) ? s1ib[idx] : 0xFFFFFFFFu;
        herald_bitonic_sort_512_desc(sv, si);
    }

    if (lid < k) {
        size_t dst_off    = ((size_t)slot_offset + (size_t)b) * (size_t)k + (size_t)lid;
        out_vals[dst_off] = sv[lid];
        out_ids[dst_off]  = si[lid];
    }
}

/// @brief Copies a contiguous float slice from `src[src_offset..src_offset+count)` into `dst` (`REQ-009`, `OCL-002`).
/// @details Used to extract the final token's hidden state from a batched prefill tensor without
///          host synchronisation. Dispatched as a 1D NDRange of `count` work-items.
/// @param[out] dst Destination buffer of length `count` floats.
/// @param[in] src Source buffer containing at least `src_offset + count` floats.
/// @param[in] src_offset Starting float element offset within `src`.
/// @param[in] count Number of float elements to copy.
/// @satisfies OCL-002-09
__kernel void herald_copy_float_slice(__global float* dst, __global const float* src, uint src_offset, uint count)
{
    uint i = (uint)get_global_id(0);
    if (i < count) {
        dst[i] = src[(size_t)src_offset + (size_t)i];
    }
}

// ============================================================================
// Section 5: Decode Sequence Mixing & Split-K FlashDecoding

/// @brief Applies weighted RMSNorm independently to each token row in a batch (`REQ-009`, `OCL-002`).
/// @details Launch as `global = batch * 256, local = 256` (one workgroup per token row).
/// @param[out] dst Output tensor `[batch, count]` floats (can alias `x`).
/// @param[in] x Input tensor `[batch, count]` floats.
/// @param[in] weight Shared per-element scale vector of length `count` floats.
/// @param[in] count Hidden dimension length per token.
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @satisfies OCL-002-09
__kernel void herald_rms_norm_batch(
    __global float* dst, __global const float* x, __global const float* weight, uint count, float eps)
{
    uint b      = (uint)get_group_id(0);
    uint lid    = (uint)get_local_id(0);
    size_t base = (size_t)b * (size_t)count;
    __local float shared[256];
    float sum_sq = 0.0f;
    for (uint i = lid; i < count; i += 256u) {
        float v = x[base + i];
        sum_sq  = fma(v, v, sum_sq);
    }
    shared[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint o = 128u; o > 0u; o >>= 1) {
        if (lid < o) {
            shared[lid] += shared[lid + o];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv = 1.0f / sqrt(shared[0] / (float)count + eps);
    for (uint i = lid; i < count; i += 256u) {
        dst[base + i] = x[base + i] * inv * weight[i];
    }
}

/// @brief Applies partial RoPE across a batch of contiguous token positions (`REQ-009`, `OCL-002`).
/// @details Token `b` in `[0, batch)` uses absolute position `pos_start + b`. Dispatched as a 1D
///          NDRange of `batch * num_heads * (head_dim - rotary_dim / 2)` work-items.
/// @param[out] dst Output tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] src Input tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] num_heads Number of attention heads.
/// @param[in] head_dim Elements per head.
/// @param[in] rotary_dim Even number of rotated elements per head (`<= head_dim`).
/// @param[in] pos_start Sequence position of token `0` in this batch.
/// @param[in] theta_base RoPE frequency base.
/// @param[in] batch Number of tokens in the batch.
/// @satisfies OCL-002-09
__kernel void herald_rope_batch(__global float* dst, __global const float* src, uint num_heads, uint head_dim,
    uint rotary_dim, uint pos_start, float theta_base, uint batch)
{
    uint gid      = (uint)get_global_id(0);
    uint half_rot = rotary_dim / 2u;
    uint stride   = head_dim - half_rot;
    uint per_tok  = num_heads * stride;
    uint total    = batch * per_tok;
    if (gid >= total) {
        return;
    }
    uint b             = gid / per_tok;
    uint rem           = gid % per_tok;
    uint h             = rem / stride;
    uint idx           = rem % stride;
    size_t head_offset = (size_t)b * (size_t)(num_heads * head_dim) + (size_t)(h * head_dim);
    if (idx < half_rot) {
        float exp_val                     = (float)(2u * idx) / (float)rotary_dim;
        float angle                       = (float)(pos_start + b) / pow(theta_base, exp_val);
        float cos_a                       = cos(angle);
        float sin_a                       = sin(angle);
        float x0                          = src[head_offset + idx];
        float x1                          = src[head_offset + half_rot + idx];
        dst[head_offset + idx]            = x0 * cos_a - x1 * sin_a;
        dst[head_offset + half_rot + idx] = x0 * sin_a + x1 * cos_a;
    } else {
        uint d               = rotary_dim + (idx - half_rot);
        dst[head_offset + d] = src[head_offset + d];
    }
}

/// @brief Appends `batch` consecutive K and V token vectors into the KV cache (`REQ-009`, `OCL-002`).
/// @details Dispatched as a 1D NDRange of `batch * kv_dim` work-items.
/// @param[out] k_cache Token-major key cache `[max_seq, kv_dim]`.
/// @param[out] v_cache Token-major value cache `[max_seq, kv_dim]`.
/// @param[in] k_src Batch key tensor `[batch, kv_dim]` floats.
/// @param[in] v_src Batch value tensor `[batch, kv_dim]` floats.
/// @param[in] pos_start First destination token slot in the KV cache.
/// @param[in] kv_dim Key/value vector length per token (`num_kv_heads * head_dim`).
/// @param[in] batch Number of tokens to append.
/// @satisfies OCL-002-09
__kernel void herald_kv_cache_append_batch(__global float* k_cache, __global float* v_cache,
    __global const float* k_src, __global const float* v_src, uint pos_start, uint kv_dim, uint batch)
{
    uint gid   = (uint)get_global_id(0);
    uint total = batch * kv_dim;
    if (gid >= total) {
        return;
    }
    size_t dst_idx   = (size_t)pos_start * (size_t)kv_dim + (size_t)gid;
    k_cache[dst_idx] = k_src[gid];
    v_cache[dst_idx] = v_src[gid];
}

/// @brief Appends `batch` consecutive K/V vectors into a quantized active KV cache (`REQ-009`, `OCL-002`).
/// @details Uses strictly OpenCL C 1.2 core `vstore_half_rte`. For `kv_type == 1 (F16)`, dispatch
///          `batch * kv_dim` work-items. For `kv_type == 2 (Q8_0)` or `3 (Q4_0)`, dispatch
///          `batch * (kv_dim / 32)` work-items (one work-item per 32-element block).
/// @param[out] k_cache Byte-addressed destination key cache buffer.
/// @param[out] v_cache Byte-addressed destination value cache buffer.
/// @param[in] k_src Batch key tensor `[batch, kv_dim]` floats.
/// @param[in] v_src Batch value tensor `[batch, kv_dim]` floats.
/// @param[in] pos_start First destination token slot in the KV cache.
/// @param[in] kv_dim Key/value vector length per token (`num_kv_heads * head_dim`).
/// @param[in] batch Number of tokens to append.
/// @param[in] kv_type Active KV cache storage format (`1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @satisfies OCL-002-09
__kernel void herald_kv_cache_append_batch_quant(__global uchar* k_cache, __global uchar* v_cache,
    __global const float* k_src, __global const float* v_src, uint pos_start, uint kv_dim, uint batch, uint kv_type)
{
    uint gid         = (uint)get_global_id(0);
    size_t row_bytes = herald_kv_bytes(kv_type, (size_t)kv_dim);

    if (kv_type == 1u) {
        uint total = batch * kv_dim;
        if (gid >= total) {
            return;
        }
        uint b         = gid / kv_dim;
        uint i         = gid % kv_dim;
        size_t row_off = ((size_t)pos_start + (size_t)b) * row_bytes;
        vstore_half_rte(k_src[gid], (size_t)i, (__global half*)(k_cache + row_off));
        vstore_half_rte(v_src[gid], (size_t)i, (__global half*)(v_cache + row_off));
        return;
    }

    uint blocks_per_row = kv_dim >> 5;
    uint total_blocks   = batch * blocks_per_row;
    if (gid >= total_blocks) {
        return;
    }
    uint b         = gid / blocks_per_row;
    uint blk       = gid % blocks_per_row;
    size_t row_off = ((size_t)pos_start + (size_t)b) * row_bytes;
    size_t base    = (size_t)b * (size_t)kv_dim + (size_t)(blk << 5);

    if (kv_type == 2u) {
        __global uchar* kb = k_cache + row_off + (size_t)blk * 34u;
        __global uchar* vb = v_cache + row_off + (size_t)blk * 34u;
        float k_amax       = 0.0f;
        float v_amax       = 0.0f;
        for (uint i = 0u; i < 32u; ++i) {
            k_amax = fmax(k_amax, fabs(k_src[base + i]));
            v_amax = fmax(v_amax, fabs(v_src[base + i]));
        }
        float kd  = k_amax / 127.0f;
        float vd  = v_amax / 127.0f;
        float kid = (kd != 0.0f) ? (1.0f / kd) : 0.0f;
        float vid = (vd != 0.0f) ? (1.0f / vd) : 0.0f;
        vstore_half_rte(kd, 0, (__global half*)kb);
        vstore_half_rte(vd, 0, (__global half*)vb);
        for (uint i = 0u; i < 32u; ++i) {
            float kq   = clamp(round(k_src[base + i] * kid), -127.0f, 127.0f);
            float vq   = clamp(round(v_src[base + i] * vid), -127.0f, 127.0f);
            kb[2u + i] = (uchar)((char)((int)kq));
            vb[2u + i] = (uchar)((char)((int)vq));
        }
        return;
    }

    __global uchar* kb = k_cache + row_off + (size_t)blk * 18u;
    __global uchar* vb = v_cache + row_off + (size_t)blk * 18u;
    float k_amax       = 0.0f;
    float k_maxv       = 0.0f;
    float v_amax       = 0.0f;
    float v_maxv       = 0.0f;
    for (uint i = 0u; i < 32u; ++i) {
        float kv = k_src[base + i];
        float vv = v_src[base + i];
        if (fabs(kv) > k_amax) {
            k_amax = fabs(kv);
            k_maxv = kv;
        }
        if (fabs(vv) > v_amax) {
            v_amax = fabs(vv);
            v_maxv = vv;
        }
    }
    float kd  = k_maxv / -8.0f;
    float vd  = v_maxv / -8.0f;
    float kid = (kd != 0.0f) ? (1.0f / kd) : 0.0f;
    float vid = (vd != 0.0f) ? (1.0f / vd) : 0.0f;
    vstore_half_rte(kd, 0, (__global half*)kb);
    vstore_half_rte(vd, 0, (__global half*)vb);
    for (uint i = 0u; i < 16u; ++i) {
        uchar k0   = (uchar)((int)clamp(k_src[base + i] * kid + 8.5f, 0.0f, 15.0f));
        uchar k1   = (uchar)((int)clamp(k_src[base + i + 16u] * kid + 8.5f, 0.0f, 15.0f));
        uchar v0   = (uchar)((int)clamp(v_src[base + i] * vid + 8.5f, 0.0f, 15.0f));
        uchar v1   = (uchar)((int)clamp(v_src[base + i + 16u] * vid + 8.5f, 0.0f, 15.0f));
        kb[2u + i] = (uchar)(k0 | (k1 << 4));
        vb[2u + i] = (uchar)(v0 | (v1 << 4));
    }
}

/// @brief Computes causal or non-causal batched grouped-query attention (GQA) via online softmax (`REQ-009`,
/// `OCL-002`).
/// @details Launch as `global = (num_q_heads * 64, batch), local = (64, 1)`. When `causal != 0`, token `b`
///          attends causally over `[0, pos_start + b + 1)`; otherwise all batch tokens attend over
///          `[0, pos_start + batch)`. Supports `F32`, `F16`, `Q8_0`, and `Q4_0` active KV caches.
/// @param[out] out Output tensor `[batch, num_q_heads, head_dim]` floats.
/// @param[in] q Query tensor `[batch, num_q_heads, head_dim]` floats.
/// @param[in] k_cache Byte-addressed token-major key cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] v_cache Byte-addressed token-major value cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] head_dim Attention head dimension.
/// @param[in] pos_start Sequence position of token `0` in this batch.
/// @param[in] scale Attention scaling factor (typically `1 / sqrt(head_dim)`).
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @param[in] batch Active token count in this batch.
/// @param[in] causal Non-zero for causal masking; zero for bidirectional block-diffusion attention.
/// @satisfies OCL-002-09
__kernel void herald_gqa_attention_batch(__global float* out, __global const float* q, __global const uchar* k_cache,
    __global const uchar* v_cache, uint num_q_heads, uint num_kv_heads, uint head_dim, uint pos_start, float scale,
    uint kv_type, uint batch, uint causal)
{
    uint qh         = (uint)get_group_id(0);
    uint b          = (uint)get_group_id(1);
    uint lid        = (uint)get_local_id(0);
    uint group_size = num_q_heads / num_kv_heads;
    uint kvh        = qh / group_size;
    // Causal mask attends [0, pos_start + b]; non-causal block-diffusion attends [0, pos_start + batch).
    uint seq_len        = (causal != 0u) ? (pos_start + b + 1u) : (pos_start + batch);
    size_t q_base       = ((size_t)b * (size_t)num_q_heads + (size_t)qh) * (size_t)head_dim;
    size_t row_bytes    = herald_kv_bytes(kv_type, (size_t)num_kv_heads * (size_t)head_dim);
    size_t head_bytes   = herald_kv_bytes(kv_type, (size_t)head_dim);
    size_t kvh_byte_off = (size_t)kvh * head_bytes;

    __local float shared_dot[64];

    if (head_dim == 256u) {
        __global const float4* q4 = (__global const float4*)q;
        size_t q4_base            = q_base >> 2;

        float4 q_reg        = q4[q4_base + lid];
        float4 acc_reg      = (float4)(0.0f);
        float running_max   = -FLT_MAX;
        float running_denom = 0.0f;

        for (uint t = 0u; t < seq_len; ++t) {
            size_t head_off = (size_t)t * row_bytes + kvh_byte_off;
            float4 k_vec    = herald_kv_load4_256(k_cache, head_off, lid, kv_type);
            shared_dot[lid] = dot(q_reg, k_vec);
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 32u) {
                shared_dot[lid] += shared_dot[lid + 32u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 16u) {
                shared_dot[lid] += shared_dot[lid + 16u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 8u) {
                shared_dot[lid] += shared_dot[lid + 8u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 4u) {
                shared_dot[lid] += shared_dot[lid + 4u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid < 2u) {
                shared_dot[lid] += shared_dot[lid + 2u];
            }
            barrier(CLK_LOCAL_MEM_FENCE);

            float score   = (shared_dot[0] + shared_dot[1]) * scale;
            float new_max = (t == 0u) ? score : fmax(running_max, score);
            float rescale = (t == 0u) ? 0.0f : exp(running_max - new_max);
            float w       = exp(score - new_max);
            running_denom = fma(running_denom, rescale, w);
            running_max   = new_max;
            float4 v_vec  = herald_kv_load4_256(v_cache, head_off, lid, kv_type);
            acc_reg       = fma(acc_reg, (float4)(rescale), (float4)(w)*v_vec);
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        ((__global float4*)out)[q4_base + lid] = acc_reg * (1.0f / running_denom);
        return;
    }

    for (uint d = lid; d < head_dim; d += 64u) {
        out[q_base + d] = 0.0f;
    }
    float running_max   = -FLT_MAX;
    float running_denom = 0.0f;
    for (uint t = 0u; t < seq_len; ++t) {
        size_t head_off = (size_t)t * row_bytes + kvh_byte_off;
        float partial   = 0.0f;
        for (uint d = lid; d < head_dim; d += 64u) {
            partial = fma(q[q_base + d], herald_kv_load_elem(k_cache, head_off, d, kv_type), partial);
        }
        shared_dot[lid] = partial;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint o = 32u; o > 0u; o >>= 1) {
            if (lid < o) {
                shared_dot[lid] += shared_dot[lid + o];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        float score   = shared_dot[0] * scale;
        float new_max = (t == 0u) ? score : fmax(running_max, score);
        float rescale = (t == 0u) ? 0.0f : exp(running_max - new_max);
        float w       = exp(score - new_max);
        running_denom = fma(running_denom, rescale, w);
        running_max   = new_max;
        for (uint d = lid; d < head_dim; d += 64u) {
            out[q_base + d] = fma(out[q_base + d], rescale, w * herald_kv_load_elem(v_cache, head_off, d, kv_type));
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv_denom = 1.0f / running_denom;
    for (uint d = lid; d < head_dim; d += 64u) {
        out[q_base + d] *= inv_denom;
    }
}

// ============================================================================
// Section 8: Q8_0 MTP & Wave32 Small-Batch Verification GEMM Kernels

/// @brief Computes grouped RMSNorm over `groups` independent streams (`REQ-019`, `OCL-002`).
/// @details One 128-lane workgroup processes one stream (`global = groups * 128, local = 128`).
/// @param[out] dst Output buffer `[groups * group_size]` floats.
/// @param[in] x Input buffer `[groups * group_size]` floats.
/// @param[in] weight Gamma vector (`group_size` when `weight_broadcast != 0`, else `weight_groups * group_size`).
/// @param[in] group_size Elements per stream.
/// @param[in] weight_broadcast Non-zero to broadcast `weight[0..group_size)` across streams.
/// @param[in] weight_groups Number of weight groups to wrap across batched tokens (`hc_count`).
/// @param[in] eps Positive stability epsilon.
/// @satisfies OCL-002-09
__kernel void herald_grouped_rms_norm(__global float* dst, __global const float* x, __global const float* weight,
    uint group_size, uint weight_broadcast, uint weight_groups, float eps)
{
    uint g       = (uint)get_group_id(0);
    uint lid     = (uint)get_local_id(0);
    uint base    = g * group_size;
    float sum_sq = 0.0f;
    for (uint i = lid; i < group_size; i += 128u) {
        float v = x[base + i];
        sum_sq  = fma(v, v, sum_sq);
    }
    __local float partial[128];
    partial[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint offset = 64u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            partial[lid] += partial[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv   = rsqrt(partial[0] / (float)group_size + eps);
    uint w_base = (weight_broadcast != 0u) ? 0u : ((g % weight_groups) * group_size);
    for (uint i = lid; i < group_size; i += 128u) {
        dst[base + i] = x[base + i] * inv * weight[w_base + i];
    }
}

/// @brief Copies a contiguous slice from each row of a token-major matrix (`REQ-008`, `REQ-019`, `OCL-002`).
/// @param[out] dst Output buffer `[batch, slice_len]` floats.
/// @param[in] src Input token-major matrix `[batch, src_stride]` floats.
/// @param[in] src_stride Elements per token row in `src`.
/// @param[in] src_offset Starting column offset within each row.
/// @param[in] slice_len Number of floats copied per token.
/// @param[in] batch Number of tokens.
/// @satisfies OCL-002-09
__kernel void herald_copy_float_slice_batch(
    __global float* dst, __global const float* src, uint src_stride, uint src_offset, uint slice_len, uint batch)
{
    uint gid   = (uint)get_global_id(0);
    uint total = batch * slice_len;
    if (gid >= total) {
        return;
    }
    uint t   = gid / slice_len;
    uint c   = gid - t * slice_len;
    dst[gid] = src[(size_t)t * (size_t)src_stride + src_offset + c];
}

/// @brief Applies in-place Hyper-Connection bottleneck activation across a batch (`REQ-019`, `OCL-002`).
/// @details When `write_lo_only != 0`, also writes the tightly packed `[batch, lo_dim]` activated
///          slice directly to `lo_only_dst` to eliminate a separate copy dispatch.
/// @param[in,out] lo_inject Buffer holding `batch * (lo_dim + hc_count)` floats.
/// @param[out] lo_only_dst Optional output buffer holding `batch * lo_dim` floats (unused when `write_lo_only == 0`).
/// @param[in] lo_dim Low-rank bottleneck width.
/// @param[in] hc_count Number of residual streams.
/// @param[in] batch Number of tokens.
/// @param[in] write_lo_only Non-zero to write activated `[0, lo_dim)` slices into `lo_only_dst`.
/// @satisfies OCL-002-09
__kernel void herald_hc_activate_lo(
    __global float* lo_inject, __global float* lo_only_dst, uint lo_dim, uint hc_count, uint batch, uint write_lo_only)
{
    uint idx    = (uint)get_global_id(0);
    uint stride = lo_dim + hc_count;
    uint total  = batch * stride;
    if (idx >= total) {
        return;
    }
    uint local_idx = idx % stride;
    float v        = lo_inject[idx] / (float)hc_count;
    if (local_idx < lo_dim) {
        float act      = v / (1.0f + exp(-v));
        lo_inject[idx] = act;
        if (write_lo_only != 0u) {
            uint t                                              = idx / stride;
            lo_only_dst[(size_t)t * (size_t)lo_dim + local_idx] = act;
        }
    } else {
        lo_inject[idx] = v;
    }
}

/// @brief Combines `hc_count` gated Hyper-Connection streams into hidden vectors across a batch (`REQ-019`, `OCL-002`).
/// @param[out] mixed_out Output matrix `[batch, hidden_dim]` floats.
/// @param[in] xn Grouped-normed streams `[batch, hc_count * hidden_dim]` floats.
/// @param[in] gate Gate logits `[batch, hc_count * hidden_dim]` floats.
/// @param[in] hc_count Number of residual streams.
/// @param[in] hidden_dim Per-stream width.
/// @param[in] batch Number of tokens.
/// @satisfies OCL-002-09
__kernel void herald_hc_combine_streams(__global float* mixed_out, __global const float* xn, __global const float* gate,
    uint hc_count, uint hidden_dim, uint batch)
{
    uint gid   = (uint)get_global_id(0);
    uint total = batch * hidden_dim;
    if (gid >= total) {
        return;
    }
    uint t    = gid / hidden_dim;
    uint d    = gid - t * hidden_dim;
    uint base = t * hc_count * hidden_dim;
    float acc = 0.0f;
    for (uint s = 0u; s < hc_count; ++s) {
        uint idx = base + s * hidden_dim + d;
        acc += xn[idx] / (1.0f + exp(-gate[idx]));
    }
    mixed_out[gid] = acc / (float)hc_count;
}

/// @brief Injects sublayer outputs back into `hc_count` Hyper-Connection residual streams across a batch (`REQ-019`,
/// `OCL-002`).
/// @param[in,out] res_hc Residual streams `[batch, hc_count * hidden_dim]` floats.
/// @param[in] block_out Sublayer outputs `[batch, hidden_dim]` floats.
/// @param[in] lo_inject Bottleneck + inject logits `[batch, lo_dim + hc_count]` floats.
/// @param[in] lo_dim Offset to inject scalars inside each token's `lo_inject` slice.
/// @param[in] hc_count Number of residual streams.
/// @param[in] hidden_dim Per-stream width.
/// @param[in] batch Number of tokens.
/// @satisfies OCL-002-10
__kernel void herald_hc_residual_inject(__global float* res_hc, __global const float* block_out,
    __global const float* lo_inject, uint lo_dim, uint hc_count, uint hidden_dim, uint batch)
{
    uint gid    = (uint)get_global_id(0);
    uint hc_dim = hc_count * hidden_dim;
    uint total  = batch * hc_dim;
    if (gid >= total) {
        return;
    }
    uint t       = gid / hc_dim;
    uint rem     = gid - t * hc_dim;
    uint s       = rem / hidden_dim;
    uint d       = rem - s * hidden_dim;
    uint lo_base = t * (lo_dim + hc_count);
    float w      = 2.0f / (1.0f + exp(-lo_inject[lo_base + lo_dim + s]));
    res_hc[gid]  = fma(w, block_out[t * hidden_dim + d], res_hc[gid]);
}

/// @brief Fused Hyper-Connection residual injection and grouped RMSNorm (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details Launch as `global = batch * hc_count * 128, local = 128`.
///          Uses a register-buffered `float4` fast path for `hidden_dim == 2048` (four `float4` registers
///          per lane, zero `res_hc` re-read after Pass 1 write) and a general scalar fallback otherwise.
/// @param[in,out] res_hc Residual streams `[batch, hc_count * hidden_dim]` floats.
/// @param[out] norm_out Normalised residual streams `[batch, hc_count * hidden_dim]` floats.
/// @param[in] block_out Sublayer outputs `[batch, hidden_dim]` floats.
/// @param[in] lo_inject Bottleneck + inject logits `[batch, lo_dim + hc_count]` floats.
/// @param[in] norm_weight RMSNorm scale weights (`hidden_dim` when `weight_broadcast != 0`, else `weight_groups *
/// hidden_dim`).
/// @param[in] lo_dim Offset to inject scalars inside each token's `lo_inject` slice.
/// @param[in] hc_count Number of residual streams.
/// @param[in] hidden_dim Per-stream width.
/// @param[in] weight_broadcast Non-zero when all streams share one weight vector.
/// @param[in] eps Positive numerical stability epsilon.
/// @param[in] weight_groups Number of repeating weight groups in `norm_weight`.
/// @param[in] batch Number of tokens.
/// @satisfies OCL-002-10
__kernel void herald_hc_residual_inject_and_norm(__global float* res_hc, __global float* norm_out,
    __global const float* block_out, __global const float* lo_inject, __global const float* norm_weight, uint lo_dim,
    uint hc_count, uint hidden_dim, uint weight_broadcast, float eps, uint weight_groups, uint batch)
{
    // OpenCL C 1.2: __local arrays must be declared in the outermost kernel scope.
    __local float partial[128];
    uint g = (uint)get_group_id(0);
    if (g >= batch * hc_count) {
        return;
    }
    uint lid      = (uint)get_local_id(0);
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
        partial[lid] = sum_sq;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint offset = 64u; offset > 0u; offset >>= 1) {
            if (lid < offset) {
                partial[lid] += partial[lid + offset];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        float inv = rsqrt(partial[0] * (1.0f / 2048.0f) + eps);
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
    partial[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint offset = 64u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            partial[lid] += partial[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv = rsqrt(partial[0] / (float)hidden_dim + eps);
    for (uint i = lid; i < hidden_dim; i += 128u) {
        norm_out[base + i] = res_hc[base + i] * inv * norm_weight[w_base + i];
    }
}

/// @brief Converts FP32 activations to IEEE-754 binary16 for bandwidth-halved All-Reduce (`REQ-008`, `REQ-019`,
/// `OCL-002`).
/// @details Uses OpenCL C 1.2 §6.12.7 `vstore_half` so no `cl_khr_fp16` pragma is required.
/// @param[out] dst Output buffer of `count` packed `ushort` FP16 elements.
/// @param[in] src Input buffer of `count` FP32 floats.
/// @param[in] count Number of elements to convert.
/// @satisfies OCL-002-10
__kernel void herald_f32_to_f16(__global ushort* dst, __global const float* src, uint count)
{
    uint idx = (uint)get_global_id(0);
    if (idx >= count) {
        return;
    }
    vstore_half(src[idx], idx, (__global half*)dst);
}

/// @brief Converts IEEE-754 binary16 activations back to FP32 after All-Reduce (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details Uses OpenCL C 1.2 §6.12.7 `vload_half` so no `cl_khr_fp16` pragma is required.
/// @param[out] dst Output buffer of `count` FP32 floats.
/// @param[in] src Input buffer of `count` packed `ushort` FP16 elements.
/// @param[in] count Number of elements to convert.
/// @satisfies OCL-002-10
__kernel void herald_f16_to_f32(__global float* dst, __global const ushort* src, uint count)
{
    uint idx = (uint)get_global_id(0);
    if (idx >= count) {
        return;
    }
    dst[idx] = vload_half(idx, (__global const half*)src);
}

/// @brief Fused per-head RMSNorm and partial NeoX RoPE (`REQ-008`, `REQ-009`, `REQ-019`, `OCL-002`).
/// @details Dispatched as `global = (num_heads * 64, batch), local = (64, 1)`.
///          Keeps normalised values in LDS for `head_dim <= 256`, saving one global round-trip.
/// @param[out] dst Output buffer `[batch, num_heads, head_dim]` floats.
/// @param[in] src Input buffer `[batch, num_heads, head_dim]` floats.
/// @param[in] weight Per-head RMSNorm scale vector `[head_dim]` floats.
/// @param[in] num_heads Number of heads per token.
/// @param[in] head_dim Elements per head (`<= 256`, even).
/// @param[in] pos_start Starting sequence position for token `0`.
/// @param[in] freq_base RoPE frequency base.
/// @param[in] rope_dim Leading rotated dimensions per head (even, `<= head_dim`).
/// @param[in] eps Small positive RMSNorm stability epsilon.
/// @satisfies OCL-002-10
__kernel void herald_head_rms_norm_rope(__global float* dst, __global const float* src, __global const float* weight,
    uint num_heads, uint head_dim, uint pos_start, float freq_base, uint rope_dim, float eps)
{
    uint h   = (uint)get_group_id(0);
    uint t   = (uint)get_group_id(1);
    uint lid = (uint)get_local_id(0);
    if (h >= num_heads) {
        return;
    }
    size_t base = ((size_t)t * (size_t)num_heads + (size_t)h) * (size_t)head_dim;
    __local float sum_buf[64];
    __local float tmp[256];

    float sum_sq = 0.0f;
    for (uint i = lid; i < head_dim; i += 64u) {
        float v = src[base + i];
        sum_sq  = fma(v, v, sum_sq);
    }
    sum_buf[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = 32u; off > 0u; off >>= 1) {
        if (lid < off) {
            sum_buf[lid] += sum_buf[lid + off];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv_rms = rsqrt(sum_buf[0] / (float)head_dim + eps);
    for (uint i = lid; i < head_dim; i += 64u) {
        tmp[i] = src[base + i] * inv_rms * weight[i];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    uint half_rope = rope_dim >> 1;
    float pos_f    = (float)(pos_start + t);
    for (uint i = lid; i < half_rope; i += 64u) {
        float exponent            = (float)(2u * i) / (float)rope_dim;
        float theta               = pos_f / pow(freq_base, exponent);
        float c                   = cos(theta);
        float s                   = sin(theta);
        float x0                  = tmp[i];
        float x1                  = tmp[i + half_rope];
        dst[base + i]             = x0 * c - x1 * s;
        dst[base + i + half_rope] = x0 * s + x1 * c;
    }
    for (uint i = rope_dim + lid; i < head_dim; i += 64u) {
        dst[base + i] = tmp[i];
    }
}

/// @brief Fused K RMSNorm, partial NeoX RoPE, and quantized K/V cache append (`REQ-008`, `REQ-009`, `REQ-019`,
/// `OCL-002`).
/// @details Dispatched as `global = (num_kv_heads * 256, batch), local = (256, 1)` for `head_dim <= 256`.
///          Supports `kv_type`: `0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0` (matching `herald_kv_cache_append_batch_quant`).
/// @param[out] k_cache Byte-addressed key cache buffer.
/// @param[out] v_cache Byte-addressed value cache buffer.
/// @param[in] k_src Unnormalized key tensor `[batch, num_kv_heads, head_dim]` floats.
/// @param[in] v_src Value tensor `[batch, num_kv_heads, head_dim]` floats.
/// @param[in] k_norm_weight Per-head key RMSNorm scale vector `[head_dim]` floats.
/// @param[in] num_kv_heads Number of KV heads per token.
/// @param[in] head_dim Elements per KV head (`<= 256`, even; multiple of 32 for `Q8_0`/`Q4_0`).
/// @param[in] pos_start First destination slot in the KV cache.
/// @param[in] freq_base RoPE frequency base.
/// @param[in] rope_dim Leading rotated dimensions per head (even, `<= head_dim`).
/// @param[in] eps Small positive RMSNorm stability epsilon.
/// @param[in] kv_type Active KV cache storage format (`0 = F32, 1 = F16, 2 = Q8_0, 3 = Q4_0`).
/// @satisfies OCL-002-10
__kernel void herald_k_norm_rope_kv_store(__global uchar* k_cache, __global uchar* v_cache, __global const float* k_src,
    __global const float* v_src, __global const float* k_norm_weight, uint num_kv_heads, uint head_dim, uint pos_start,
    float freq_base, uint rope_dim, float eps, uint kv_type)
{
    uint h   = (uint)get_group_id(0);
    uint t   = (uint)get_group_id(1);
    uint lid = (uint)get_local_id(0);
    if (h >= num_kv_heads) {
        return;
    }
    uint kv_dim        = num_kv_heads * head_dim;
    size_t src_base    = ((size_t)t * (size_t)num_kv_heads + (size_t)h) * (size_t)head_dim;
    size_t row_bytes   = herald_kv_bytes(kv_type, (size_t)kv_dim);
    size_t dst_row_off = ((size_t)pos_start + (size_t)t) * row_bytes;

    __local float red[256];
    __local float k_tmp[256];

    float val = (lid < head_dim) ? k_src[src_base + lid] : 0.0f;
    red[lid]  = val * val;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = 128u; off > 0u; off >>= 1) {
        if (lid < off) {
            red[lid] += red[lid + off];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv_rms = rsqrt(red[0] / (float)head_dim + eps);
    if (lid < head_dim) {
        k_tmp[lid] = val * inv_rms * k_norm_weight[lid];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    uint half_rope = rope_dim >> 1;
    if (lid < half_rope) {
        float pos_f            = (float)(pos_start + t);
        float exponent         = (float)(2u * lid) / (float)rope_dim;
        float theta            = pos_f / pow(freq_base, exponent);
        float c                = cos(theta);
        float s                = sin(theta);
        float x0               = k_tmp[lid];
        float x1               = k_tmp[lid + half_rope];
        k_tmp[lid]             = x0 * c - x1 * s;
        k_tmp[lid + half_rope] = x0 * s + x1 * c;
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    if (kv_type == 0u) {
        if (lid < head_dim) {
            size_t out_off = ((size_t)h * (size_t)head_dim + (size_t)lid) * sizeof(float);
            *((__global float*)(k_cache + dst_row_off + out_off)) = k_tmp[lid];
            *((__global float*)(v_cache + dst_row_off + out_off)) = v_src[src_base + lid];
        }
        return;
    }
    if (kv_type == 1u) {
        if (lid < head_dim) {
            size_t elem = (size_t)h * (size_t)head_dim + (size_t)lid;
            vstore_half_rte(k_tmp[lid], elem, (__global half*)(k_cache + dst_row_off));
            vstore_half_rte(v_src[src_base + lid], elem, (__global half*)(v_cache + dst_row_off));
        }
        return;
    }

    // Q8_0 (kv_type == 2) and Q4_0 (kv_type == 3): one work-item per 32-element block.
    uint blocks_per_head = head_dim >> 5;
    if (lid >= blocks_per_head) {
        return;
    }
    uint blk      = h * blocks_per_head + lid;
    uint k_off    = lid << 5;
    size_t v_base = src_base + (size_t)k_off;

    if (kv_type == 2u) {
        __global uchar* kb = k_cache + dst_row_off + (size_t)blk * 34u;
        __global uchar* vb = v_cache + dst_row_off + (size_t)blk * 34u;
        float k_amax       = 0.0f;
        float v_amax       = 0.0f;
        for (uint i = 0u; i < 32u; ++i) {
            k_amax = fmax(k_amax, fabs(k_tmp[k_off + i]));
            v_amax = fmax(v_amax, fabs(v_src[v_base + i]));
        }
        float kd  = k_amax / 127.0f;
        float vd  = v_amax / 127.0f;
        float kid = (kd != 0.0f) ? (1.0f / kd) : 0.0f;
        float vid = (vd != 0.0f) ? (1.0f / vd) : 0.0f;
        vstore_half_rte(kd, 0, (__global half*)kb);
        vstore_half_rte(vd, 0, (__global half*)vb);
        for (uint i = 0u; i < 32u; ++i) {
            kb[2u + i] = (uchar)((char)((int)clamp(round(k_tmp[k_off + i] * kid), -127.0f, 127.0f)));
            vb[2u + i] = (uchar)((char)((int)clamp(round(v_src[v_base + i] * vid), -127.0f, 127.0f)));
        }
        return;
    }

    __global uchar* kb = k_cache + dst_row_off + (size_t)blk * 18u;
    __global uchar* vb = v_cache + dst_row_off + (size_t)blk * 18u;
    float k_amax       = 0.0f;
    float k_maxv       = 0.0f;
    float v_amax       = 0.0f;
    float v_maxv       = 0.0f;
    for (uint i = 0u; i < 32u; ++i) {
        float kv = k_tmp[k_off + i];
        float vv = v_src[v_base + i];
        if (fabs(kv) > k_amax) {
            k_amax = fabs(kv);
            k_maxv = kv;
        }
        if (fabs(vv) > v_amax) {
            v_amax = fabs(vv);
            v_maxv = vv;
        }
    }
    float kd  = k_maxv / -8.0f;
    float vd  = v_maxv / -8.0f;
    float kid = (kd != 0.0f) ? (1.0f / kd) : 0.0f;
    float vid = (vd != 0.0f) ? (1.0f / vd) : 0.0f;
    vstore_half_rte(kd, 0, (__global half*)kb);
    vstore_half_rte(vd, 0, (__global half*)vb);
    for (uint i = 0u; i < 16u; ++i) {
        uchar k0   = (uchar)((int)clamp(k_tmp[k_off + i] * kid + 8.5f, 0.0f, 15.0f));
        uchar k1   = (uchar)((int)clamp(k_tmp[k_off + i + 16u] * kid + 8.5f, 0.0f, 15.0f));
        uchar v0   = (uchar)((int)clamp(v_src[v_base + i] * vid + 8.5f, 0.0f, 15.0f));
        uchar v1   = (uchar)((int)clamp(v_src[v_base + i + 16u] * vid + 8.5f, 0.0f, 15.0f));
        kb[2u + i] = (uchar)(k0 | (k1 << 4));
        vb[2u + i] = (uchar)(v0 | (v1 << 4));
    }
}

/// @brief Softmax + top-K expert selection + renormalization on device (`REQ-019`, `OCL-002`).
/// @details Launch as `global = (256, batch), local = (256, 1)`.
///          Uses parallel 256-lane LDS argmax reductions for `num_experts <= 256` (matching
///          `Qwen4-35B-A3B`) with deterministic lower-index tie breaking.
/// @param[out] expert_ids Output `uint` indices `[batch, top_k]`.
/// @param[out] expert_weights Output normalised weights `[batch, top_k]`.
/// @param[in] router_logits Input router logits `[batch, num_experts]`.
/// @param[in] num_experts Total expert count.
/// @param[in] top_k Active experts selected (`1 <= top_k <= 16`).
/// @satisfies OCL-002-10
__kernel void herald_moe_topk_router(__global uint* expert_ids, __global float* expert_weights,
    __global const float* router_logits, uint num_experts, uint top_k)
{
    uint lid                   = (uint)get_local_id(0);
    uint t                     = (uint)get_group_id(1);
    __global const float* r_in = router_logits + (size_t)t * (size_t)num_experts;
    __global uint* id_out      = expert_ids + (size_t)t * (size_t)top_k;
    __global float* w_out      = expert_weights + (size_t)t * (size_t)top_k;

    __local float lval[256];
    __local uint lidx[256];
    __local float probs[256];
    float my_max = -INFINITY;
    for (uint e = lid; e < num_experts; e += 256u) {
        float v = r_in[e];
        if (v > my_max) {
            my_max = v;
        }
    }
    lval[lid] = my_max;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = 128u; off > 0u; off >>= 1) {
        if (lid < off && lval[lid + off] > lval[lid]) {
            lval[lid] = lval[lid + off];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float max_val = lval[0];

    float my_sum = 0.0f;
    for (uint e = lid; e < num_experts; e += 256u) {
        float ev = exp(r_in[e] - max_val);
        my_sum += ev;
        if (num_experts <= 256u) {
            probs[e] = ev;
        }
    }
    lval[lid] = my_sum;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = 128u; off > 0u; off >>= 1) {
        if (lid < off) {
            lval[lid] += lval[lid + off];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv_sum = (lval[0] > 0.0f) ? (1.0f / lval[0]) : 0.0f;

    if (num_experts <= 256u) {
        if (lid < num_experts) {
            probs[lid] *= inv_sum;
        } else {
            probs[lid] = -1.0f;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint k = 0u; k < top_k; ++k) {
            lval[lid] = probs[lid];
            lidx[lid] = lid;
            barrier(CLK_LOCAL_MEM_FENCE);
            for (uint off = 128u; off > 0u; off >>= 1) {
                if (lid < off) {
                    float rv = lval[lid + off];
                    uint ri  = lidx[lid + off];
                    float lv = lval[lid];
                    uint li  = lidx[lid];
                    if (rv > lv || (rv == lv && ri < li)) {
                        lval[lid] = rv;
                        lidx[lid] = ri;
                    }
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
            if (lid == 0u) {
                uint best_i   = lidx[0];
                id_out[k]     = best_i;
                w_out[k]      = lval[0];
                probs[best_i] = -1.0f;
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid == 0u) {
            float top_sum = 0.0f;
            for (uint k = 0u; k < top_k; ++k) {
                top_sum += w_out[k];
            }
            float inv_top = (top_sum > 0.0f) ? (1.0f / top_sum) : 0.0f;
            for (uint k = 0u; k < top_k; ++k) {
                w_out[k] *= inv_top;
            }
        }
        return;
    }

    if (lid == 0u) {
        float top_sum = 0.0f;
        for (uint k = 0u; k < top_k; ++k) {
            uint best_idx   = 0u;
            float best_prob = -1.0f;
            for (uint e = 0u; e < num_experts; ++e) {
                uint used = 0u;
                for (uint p = 0u; p < k; ++p) {
                    if (id_out[p] == e) {
                        used = 1u;
                        break;
                    }
                }
                if (used != 0u) {
                    continue;
                }
                float prob = exp(r_in[e] - max_val) * inv_sum;
                if (prob > best_prob) {
                    best_prob = prob;
                    best_idx  = e;
                }
            }
            id_out[k] = best_idx;
            w_out[k]  = best_prob;
            top_sum += best_prob;
        }
        float inv_top = (top_sum > 0.0f) ? (1.0f / top_sum) : 0.0f;
        for (uint k = 0u; k < top_k; ++k) {
            w_out[k] *= inv_top;
        }
    }
}

/// @brief Combines weighted routed expert outputs with the sigmoid-gated shared expert across a batch (`REQ-019`,
/// `OCL-002`).
/// @param[out] dst Output matrix `[batch, hidden_dim]` floats.
/// @param[in] expert_outs Stacked expert outputs `[batch * top_k, hidden_dim]` floats.
/// @param[in] expert_weights Normalised routing weights `[batch, top_k]` floats.
/// @param[in] shared_out Shared expert outputs `[batch, hidden_dim]` floats.
/// @param[in] shared_gate_logit Shared expert gate logits `[batch]` floats.
/// @param[in] hidden_dim Hidden dimension length.
/// @param[in] top_k Active expert count per token.
/// @param[in] batch Number of tokens.
/// @satisfies OCL-002-10
__kernel void herald_moe_weighted_combine(__global float* dst, __global const float* expert_outs,
    __global const float* expert_weights, __global const float* shared_out, __global const float* shared_gate_logit,
    uint hidden_dim, uint top_k, uint batch)
{
    uint gid   = (uint)get_global_id(0);
    uint total = batch * hidden_dim;
    if (gid >= total) {
        return;
    }
    uint t         = gid / hidden_dim;
    uint d         = gid - t * hidden_dim;
    float sh_scale = 1.0f / (1.0f + exp(-shared_gate_logit[t]));
    float acc      = shared_out[gid] * sh_scale;
    uint w_base    = t * top_k;
    for (uint k = 0u; k < top_k; ++k) {
        acc = fma(expert_outs[(w_base + k) * hidden_dim + d], expert_weights[w_base + k], acc);
    }
    dst[gid] = acc;
}

/// @brief Builds a CSR expert-to-slot schedule grouping active MoE slots by expert ID (`REQ-008`, `REQ-019`,
/// `OCL-002`).
/// @details Launch as `global = 256, local = 256`. Uses a parallel LDS histogram,
///          exclusive prefix sum, and atomic scatter for `num_experts <= 256` (covering
///          `Qwen4-35B-A3B`), with a single-lane sequential fallback for larger expert counts.
/// @param[out] expert_offsets Output CSR offsets `[num_experts + 1]` uint.
/// @param[out] sorted_slots Output active slot permutation `[active_count]` uint.
/// @param[in] expert_ids Input expert IDs `[active_count]` uint in `[0, num_experts)`.
/// @param[in] active_count Total active slots (`batch * top_k`).
/// @param[in] num_experts Total number of experts in the layer.
/// @satisfies OCL-002-10
__kernel void herald_moe_build_schedule(__global uint* expert_offsets, __global uint* sorted_slots,
    __global const uint* expert_ids, uint active_count, uint num_experts)
{
    uint lid = (uint)get_local_id(0);
    __local uint counts[256];
    __local uint offs[256];
    if (num_experts <= 256u) {
        counts[lid] = 0u;
        barrier(CLK_LOCAL_MEM_FENCE);

        for (uint k = lid; k < active_count; k += 256u) {
            uint e = expert_ids[k];
            if (e < num_experts) {
                atomic_inc(&counts[e]);
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        // Inclusive Hillis-Steele scan in LDS (double-barrier avoids RAW/WAR hazards).
        offs[lid] = (lid < num_experts) ? counts[lid] : 0u;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint step = 1u; step < 256u; step <<= 1) {
            uint add_val = (lid >= step) ? offs[lid - step] : 0u;
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid >= step) {
                offs[lid] += add_val;
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }

        if (lid == 0u) {
            expert_offsets[0] = 0u;
        }
        if (lid < num_experts) {
            uint incl                = offs[lid];
            expert_offsets[lid + 1u] = incl;
            counts[lid]              = incl - counts[lid];
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        for (uint k = lid; k < active_count; k += 256u) {
            uint e = expert_ids[k];
            if (e < num_experts) {
                uint pos          = atomic_inc(&counts[e]);
                sorted_slots[pos] = k;
            }
        }
        return;
    }

    if (lid == 0u) {
        for (uint e = 0u; e <= num_experts; ++e) {
            expert_offsets[e] = 0u;
        }
        for (uint k = 0u; k < active_count; ++k) {
            uint e = expert_ids[k];
            if (e < num_experts) {
                expert_offsets[e + 1u] += 1u;
            }
        }
        for (uint e = 0u; e < num_experts; ++e) {
            expert_offsets[e + 1u] += expert_offsets[e];
        }
        for (uint e = 0u; e < num_experts; ++e) {
            uint start = expert_offsets[e];
            uint cur   = start;
            for (uint k = 0u; k < active_count; ++k) {
                if (expert_ids[k] == e) {
                    sorted_slots[cur++] = k;
                }
            }
        }
    }
}

/// @brief Concatenates repeated token embeddings and per-stream hidden states for Qwen4 MTP (`REQ-008`, `REQ-019`,
/// `OCL-002`).
/// @details Dispatched as a 1D NDRange of `batch * hc_count * (2 * hidden_dim)` work-items.
///          Writes `[e_norm; h_norm]` per `(batch, stream)` row matching `llama.cpp` `graph_mtp`.
/// @param[out] dst Output buffer `[batch, hc_count, 2 * hidden_dim]` floats.
/// @param[in] e_norm RMS-normed token embeddings `[batch, hidden_dim]` floats.
/// @param[in] h_norm Grouped-RMS-normed Hyper-Connection hidden states `[batch, hc_count, hidden_dim]` floats.
/// @param[in] hc_count Number of parallel Hyper-Connection streams (`> 0`).
/// @param[in] hidden_dim Per-stream hidden width (`> 0`).
/// @param[in] batch Number of tokens (`> 0`).
/// @satisfies OCL-002-10
__kernel void herald_mtp_concat_hc(__global float* dst, __global const float* e_norm, __global const float* h_norm,
    uint hc_count, uint hidden_dim, uint batch)
{
    uint gid        = (uint)get_global_id(0);
    uint out_stride = 2u * hidden_dim;
    uint total      = batch * hc_count * out_stride;
    if (gid >= total) {
        return;
    }
    uint row = gid / out_stride;
    uint col = gid - row * out_stride;
    uint b   = row / hc_count;
    if (col < hidden_dim) {
        dst[gid] = e_norm[(size_t)b * (size_t)hidden_dim + (size_t)col];
    } else {
        dst[gid] = h_norm[(size_t)row * (size_t)hidden_dim + (size_t)(col - hidden_dim)];
    }
}

/// @brief Pools newly completed QSA indexer key blocks into the F16 pooled key cache (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details Launch with `global = num_blocks * 64, local = 64`. Each workgroup pools one
///          completed block `b = first_block + get_group_id(0)` by averaging `compress_ratio` un-normed
///          raw keys from `idx_k_raw_ring` (when `m < pos_start`) or `k_raw` (when `m >= pos_start`),
///          applying RMSNorm(`k_norm`, `eps`), half-split NeoX partial RoPE at `b * compress_ratio + rope_pos_offset`,
///          and storing `F16` via `vstore_half_rte`.
/// @param[out] idx_k_pool_cache Pooled indexer key cache `[max_pools, idx_dim]` (`half`).
/// @param[in,out] idx_k_raw_ring Raw indexer key ring `[16, idx_dim]` (`float`).
/// @param[in] k_raw Newly computed raw indexer keys `[batch, idx_dim]` (`float`).
/// @param[in] k_norm Indexer key RMSNorm scale `[idx_dim]` (`float`).
/// @param[in] first_block First block index to pool in this launch.
/// @param[in] pos_start Starting sequence position of `k_raw[0]`.
/// @param[in] idx_dim Indexer head dimension (`> 0`, even).
/// @param[in] compress_ratio Cells per pooled block (`1 <= compress_ratio <= 8`).
/// @param[in] rope_pos_offset Offset added to block start position for RoPE (`0` trunk, `1` MTP).
/// @param[in] theta_base RoPE frequency base (`> 0`).
/// @param[in] rotary_dim Leading rotated dimensions (`0` means `idx_dim`).
/// @param[in] eps Positive RMSNorm stability epsilon (`> 0`).
/// @param[in] append_key Store the single closing key when the ring has distinct storage.
/// @satisfies OCL-002-18
__kernel void herald_qsa_pool_keys(__global half* idx_k_pool_cache, __global float* idx_k_raw_ring,
    __global const float* k_raw, __global const float* k_norm, uint first_block, uint pos_start, uint idx_dim,
    uint compress_ratio, uint rope_pos_offset, float theta_base, uint rotary_dim, float eps, uint append_key)
{
    uint b        = first_block + (uint)get_group_id(0);
    uint lid      = (uint)get_local_id(0);
    uint b_start  = b * compress_ratio;
    float inv_cr  = 1.0f / (float)compress_ratio;
    uint rot      = (rotary_dim == 0u) ? idx_dim : rotary_dim;
    uint half_rot = rot >> 1;

    __local float shared_buf[256];
    __local float shared_sum[64];

    float local_sq = 0.0f;
    for (uint d = lid; d < idx_dim; d += 64u) {
        float acc = 0.0f;
        for (uint m = 0u; m < compress_ratio; ++m) {
            uint pos  = b_start + m;
            float val = (pos < pos_start) ? idx_k_raw_ring[(size_t)(pos & 15u) * (size_t)idx_dim + (size_t)d]
                                          : k_raw[(size_t)(pos - pos_start) * (size_t)idx_dim + (size_t)d];
            acc += val;
        }
        // OCL-002-18. The last key comes from input. Earlier keys occupy distinct slots in this group.
        if (append_key != 0u)
            idx_k_raw_ring[(size_t)(pos_start & 15u) * (size_t)idx_dim + (size_t)d] = k_raw[d];
        float mean_v = acc * inv_cr;
        if (d < 256u) {
            shared_buf[d] = mean_v;
        }
        local_sq += mean_v * mean_v;
    }
    shared_sum[lid] = local_sq;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint stride = 32u; stride > 0u; stride >>= 1) {
        if (lid < stride) {
            shared_sum[lid] += shared_sum[lid + stride];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float inv_rms = rsqrt(shared_sum[0] / (float)idx_dim + eps);

    for (uint d = lid; d < idx_dim; d += 64u) {
        shared_buf[d] = shared_buf[d] * inv_rms * k_norm[d];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    float rope_pos  = (float)(b_start + rope_pos_offset);
    size_t dst_base = (size_t)b * (size_t)idx_dim;
    for (uint i = lid; i < half_rot; i += 64u) {
        float exp_val = (float)(2u * i) / (float)rot;
        float angle   = rope_pos / pow(theta_base, exp_val);
        float ca      = cos(angle);
        float sa      = sin(angle);
        float x0      = shared_buf[i];
        float x1      = shared_buf[half_rot + i];
        vstore_half_rte(x0 * ca - x1 * sa, dst_base + (size_t)i, idx_k_pool_cache);
        vstore_half_rte(x0 * sa + x1 * ca, dst_base + (size_t)(half_rot + i), idx_k_pool_cache);
    }
    for (uint d = rot + lid; d < idx_dim; d += 64u) {
        vstore_half_rte(shared_buf[d], dst_base + (size_t)d, idx_k_pool_cache);
    }
}

/// @brief Updates the 16-slot QSA raw indexer key ring buffer (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details Copies the trailing `copy_count = min(batch, 16)` rows of `k_raw` into `idx_k_raw_ring[(pos & 15)]`.
/// @param[out] idx_k_raw_ring Raw indexer key ring `[16, idx_dim]` (`float`).
/// @param[in] k_raw Newly computed raw indexer keys `[batch, idx_dim]` (`float`).
/// @param[in] pos_start Starting sequence position of `k_raw[0]`.
/// @param[in] copy_start Index in `k_raw` where the trailing copy starts (`batch - copy_count`).
/// @param[in] copy_count Number of rows to copy (`1..16`).
/// @param[in] idx_dim Indexer head dimension (`> 0`).
/// @satisfies OCL-002-11
__kernel void herald_qsa_update_raw_ring(__global float* idx_k_raw_ring, __global const float* k_raw, uint pos_start,
    uint copy_start, uint copy_count, uint idx_dim)
{
    uint gid   = (uint)get_global_id(0);
    uint total = copy_count * idx_dim;
    if (gid >= total) {
        return;
    }
    uint r                                                     = gid / idx_dim;
    uint d                                                     = gid - r * idx_dim;
    uint src_row                                               = copy_start + r;
    uint slot                                                  = (pos_start + src_row) & 15u;
    idx_k_raw_ring[(size_t)slot * (size_t)idx_dim + (size_t)d] = k_raw[(size_t)src_row * (size_t)idx_dim + (size_t)d];
}

/// @brief Computes rectified multi-head QSA indexer scores against pooled F16 keys (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details Dispatched as 2D `(max_pools_padded, batch)`. Stores `(1/sqrt(idx_dim)) * sum_h max(0, dot(q[t,h],
/// pool[b]))`
///          for visible pools `b < (pos_start + t + 1) / compress_ratio`.
/// @param[out] scores Output score matrix `[batch, max_pools]` (`float`).
/// @param[in] idx_q Normed and RoPE-rotated indexer queries `[batch, idx_heads, idx_dim]` (`float`).
/// @param[in] idx_k_pool_cache Pooled indexer key cache `[max_pools, idx_dim]` (`half`).
/// @param[in] pos_start Starting sequence position of `idx_q[0]`.
/// @param[in] max_pools Stride between per-token rows in `scores`.
/// @param[in] idx_heads Number of indexer query heads.
/// @param[in] idx_dim Indexer head dimension.
/// @param[in] compress_ratio Cells per pooled block.
/// @satisfies OCL-002-11
__kernel void herald_qsa_score_pools(__global float* scores, __global const float* idx_q,
    __global const half* idx_k_pool_cache, uint pos_start, uint max_pools, uint idx_heads, uint idx_dim,
    uint compress_ratio)
{
    uint b = (uint)get_global_id(0);
    uint t = (uint)get_global_id(1);
    if (b >= max_pools) {
        return;
    }
    uint num_pools = (pos_start + t + 1u) / compress_ratio;
    if (b >= num_pools) {
        scores[(size_t)t * (size_t)max_pools + (size_t)b] = -1.0f;
        return;
    }
    float inv_sqrt    = rsqrt((float)idx_dim);
    size_t k_base     = (size_t)b * (size_t)idx_dim;
    size_t q_tok_base = (size_t)t * (size_t)idx_heads * (size_t)idx_dim;
    float total       = 0.0f;
    for (uint h = 0u; h < idx_heads; ++h) {
        size_t q_base = q_tok_base + (size_t)h * (size_t)idx_dim;
        float dot_v   = 0.0f;
        for (uint d = 0u; d < idx_dim; ++d) {
            dot_v = fma(idx_q[q_base + (size_t)d], vload_half(k_base + (size_t)d, idx_k_pool_cache), dot_v);
        }
        if (dot_v > 0.0f) {
            total += dot_v;
        }
    }
    scores[(size_t)t * (size_t)max_pools + (size_t)b] = total * inv_sqrt;
}

/// @brief Selects top-K pooled QSA blocks via exact 4-pass radix histogram and emits ascending KV indices (`REQ-008`,
/// `REQ-019`, `OCL-002`).
/// @details Launch with `global = batch * 256, local = 256`. Uses zero global atomics and
///          matches `CpuBackend::qsaScoreAndSelectTopK` tie-breaking (`smaller block id first`) bit-for-bit.
/// @param[out] out_indices Output selected KV positions `[batch, max_selected]` (`uint`).
/// @param[out] out_counts Output valid selected position count `[batch]` (`uint`).
/// @param[in] scores Score matrix `[batch, max_pools]` (`float`).
/// @param[in] pos_start Starting sequence position of token `0`.
/// @param[in] max_pools Stride between per-token rows in `scores`.
/// @param[in] compress_ratio Cells per pooled block.
/// @param[in] top_pools Maximum number of pooled blocks to keep (`top_k / compress_ratio`).
/// @param[in] max_selected Stride between per-token rows in `out_indices`.
/// @satisfies OCL-002-11
__kernel void herald_qsa_select_topk_pools(__global uint* out_indices, __global uint* out_counts,
    __global const float* scores, uint pos_start, uint max_pools, uint compress_ratio, uint top_pools,
    uint max_selected)
{
    uint t             = (uint)get_group_id(0);
    uint lid           = (uint)get_local_id(0);
    uint seq_len       = pos_start + t + 1u;
    uint num_pools     = seq_len / compress_ratio;
    uint tail_len      = seq_len - num_pools * compress_ratio;
    __global uint* dst = out_indices + (size_t)t * (size_t)max_selected;

    if (num_pools <= top_pools) {
        for (uint p = lid; p < seq_len; p += 256u) {
            dst[p] = p;
        }
        if (lid == 0u) {
            out_counts[t] = seq_len;
        }
        return;
    }

    __global const float* row = scores + (size_t)t * (size_t)max_pools;
    __local uint hist[256];
    __local uint scan[256];
    __local uint shared_thresh;
    __local uint shared_rem;

    if (lid == 0u) {
        shared_thresh = 0u;
        shared_rem    = top_pools;
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    // 4-pass MSB-first 256-bin radix search over order-preserving non-negative IEEE 754 float keys.
    for (int shift = 24; shift >= 0; shift -= 8) {
        hist[lid] = 0u;
        barrier(CLK_LOCAL_MEM_FENCE);

        uint prefix      = shared_thresh;
        uint prefix_mask = (shift == 24) ? 0u : (0xFFFFFFFFu << (uint)(shift + 8));
        for (uint b = lid; b < num_pools; b += 256u) {
            float s  = row[b];
            uint key = (s > 0.0f) ? as_uint(s) : 0u;
            if ((key & prefix_mask) == prefix) {
                uint digit = (key >> (uint)shift) & 0xFFu;
                atomic_inc(&hist[digit]);
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        if (lid == 0u) {
            uint rem = shared_rem;
            for (int d = 255; d >= 0; --d) {
                uint cnt = hist[d];
                if (cnt >= rem) {
                    shared_thresh = prefix | ((uint)d << (uint)shift);
                    shared_rem    = rem;
                    break;
                }
                rem -= cnt;
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    uint thresh = shared_thresh;
    // Count strictly greater keys across chunks to compute exact quota for tie-key blocks.
    uint local_gt = 0u;
    for (uint b = lid; b < num_pools; b += 256u) {
        float s  = row[b];
        uint key = (s > 0.0f) ? as_uint(s) : 0u;
        if (key > thresh) {
            ++local_gt;
        }
    }
    scan[lid] = local_gt;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint stride = 128u; stride > 0u; stride >>= 1) {
        if (lid < stride) {
            scan[lid] += scan[lid + stride];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    uint tie_quota = (top_pools > scan[0]) ? (top_pools - scan[0]) : 0u;

    // Emit selected blocks in strictly ascending order with deterministic tie-breaking (smaller b first).
    uint out_pos      = 0u;
    uint ties_emitted = 0u;
    for (uint base = 0u; base < num_pools; base += 256u) {
        uint b     = base + lid;
        uint is_gt = 0u;
        uint is_eq = 0u;
        if (b < num_pools) {
            float s  = row[b];
            uint key = (s > 0.0f) ? as_uint(s) : 0u;
            is_gt    = (key > thresh) ? 1u : 0u;
            is_eq    = (key == thresh) ? 1u : 0u;
        }
        // Inclusive scan of equal-key flags in this chunk.
        hist[lid] = is_eq;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint step = 1u; step < 256u; step <<= 1) {
            uint add_v = (lid >= step) ? hist[lid - step] : 0u;
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid >= step) {
                hist[lid] += add_v;
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        uint eq_incl    = hist[lid];
        uint eq_rank    = eq_incl - is_eq;
        uint pick       = (is_gt || (is_eq && (ties_emitted + eq_rank) < tie_quota)) ? 1u : 0u;
        uint chunk_ties = hist[255];

        // Inclusive scan of picked flags in this chunk.
        scan[lid] = pick;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint step = 1u; step < 256u; step <<= 1) {
            uint add_v = (lid >= step) ? scan[lid - step] : 0u;
            barrier(CLK_LOCAL_MEM_FENCE);
            if (lid >= step) {
                scan[lid] += add_v;
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (pick) {
            uint dst_block = out_pos + (scan[lid] - 1u);
            uint kv_base   = b * compress_ratio;
            uint out_base  = dst_block * compress_ratio;
            for (uint m = 0u; m < compress_ratio; ++m) {
                dst[out_base + m] = kv_base + m;
            }
        }
        out_pos += scan[255];
        ties_emitted += chunk_ties;
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    uint tail_base     = num_pools * compress_ratio;
    uint out_tail_base = top_pools * compress_ratio;
    if (lid < tail_len) {
        dst[out_tail_base + lid] = tail_base + lid;
    }
    if (lid == 0u) {
        out_counts[t] = out_tail_base + tail_len;
    }
}

/// @brief Single-query sparse Grouped Query Attention gathering KV positions from `selected_indices` (`REQ-008`,
/// `REQ-019`, `OCL-002`).
/// @details Launch as `global = num_q_heads * 64, local = 64`.
/// @param[out] out Output buffer `[num_q_heads, head_dim]` (`float`).
/// @param[in] q Query buffer `[num_q_heads, head_dim]` (`float`).
/// @param[in] k_cache Byte-addressed key cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] v_cache Byte-addressed value cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] selected_indices Selected KV positions `[max_selected]` (`uint`).
/// @param[in] selected_count Valid selected count `[1]` (`uint`).
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] head_dim Attention head dimension.
/// @param[in] scale Attention scaling factor.
/// @param[in] kv_type Active KV cache storage format (`0=F32, 1=F16, 2=Q8_0, 3=Q4_0`).
/// @satisfies OCL-002-11
__kernel void herald_gqa_attention_sparse(__global float* out, __global const float* q, __global const uchar* k_cache,
    __global const uchar* v_cache, __global const uint* selected_indices, __global const uint* selected_count,
    uint num_q_heads, uint num_kv_heads, uint head_dim, float scale, uint kv_type)
{
    if ((num_kv_heads == 0u) || (num_q_heads < num_kv_heads) || (kv_type > 3u)) {
        return;
    }
    uint qh             = (uint)get_group_id(0);
    uint lid            = (uint)get_local_id(0);
    uint group_size     = num_q_heads / num_kv_heads;
    uint kvh            = qh / group_size;
    uint count          = selected_count[0];
    size_t q_base       = (size_t)qh * (size_t)head_dim;
    size_t row_bytes    = herald_kv_bytes(kv_type, (size_t)num_kv_heads * (size_t)head_dim);
    size_t head_bytes   = herald_kv_bytes(kv_type, (size_t)head_dim);
    size_t kvh_byte_off = (size_t)kvh * head_bytes;

    __local float shared_dot[64];
    float running_max   = -FLT_MAX;
    float running_denom = 0.0f;

    if (head_dim == 256u) {
        __global const float4* q4 = (__global const float4*)q;
        float4 q_reg              = q4[(q_base >> 2) + lid];
        float4 acc_reg            = (float4)(0.0f);
        for (uint i = 0u; i < count; ++i) {
            uint pos        = selected_indices[i];
            size_t head_off = (size_t)pos * row_bytes + kvh_byte_off;
            float4 k_vec    = herald_kv_load4_256(k_cache, head_off, lid, kv_type);
            shared_dot[lid] = dot(q_reg, k_vec);
            barrier(CLK_LOCAL_MEM_FENCE);
            for (uint s = 32u; s > 0u; s >>= 1) {
                if (lid < s) {
                    shared_dot[lid] += shared_dot[lid + s];
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
            float score   = shared_dot[0] * scale;
            float new_max = (i == 0u) ? score : fmax(running_max, score);
            float rescale = (i == 0u) ? 0.0f : exp(running_max - new_max);
            float w       = exp(score - new_max);
            running_denom = fma(running_denom, rescale, w);
            running_max   = new_max;
            float4 v_vec  = herald_kv_load4_256(v_cache, head_off, lid, kv_type);
            acc_reg       = fma(acc_reg, (float4)(rescale), (float4)(w)*v_vec);
        }
        float inv_d                                  = (running_denom > 0.0f) ? (1.0f / running_denom) : 0.0f;
        ((__global float4*)out)[(q_base >> 2) + lid] = acc_reg * inv_d;
        return;
    }

    float acc[8];
    for (uint j = 0u; j < 8u; ++j) {
        acc[j] = 0.0f;
    }
    for (uint i = 0u; i < count; ++i) {
        uint pos        = selected_indices[i];
        size_t head_off = (size_t)pos * row_bytes + kvh_byte_off;
        float d_part    = 0.0f;
        for (uint d = lid; d < head_dim; d += 64u) {
            d_part += q[q_base + d] * herald_kv_load_elem(k_cache, head_off, d, kv_type);
        }
        shared_dot[lid] = d_part;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint s = 32u; s > 0u; s >>= 1) {
            if (lid < s) {
                shared_dot[lid] += shared_dot[lid + s];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        float score   = shared_dot[0] * scale;
        float new_max = (i == 0u) ? score : fmax(running_max, score);
        float rescale = (i == 0u) ? 0.0f : exp(running_max - new_max);
        float w       = exp(score - new_max);
        running_denom = fma(running_denom, rescale, w);
        running_max   = new_max;
        for (uint j = 0u; j < 8u; ++j) {
            uint d = lid + j * 64u;
            if (d < head_dim) {
                acc[j] = fma(acc[j], rescale, w * herald_kv_load_elem(v_cache, head_off, d, kv_type));
            }
        }
    }
    float inv_d = (running_denom > 0.0f) ? (1.0f / running_denom) : 0.0f;
    for (uint j = 0u; j < 8u; ++j) {
        uint d = lid + j * 64u;
        if (d < head_dim) {
            out[q_base + d] = acc[j] * inv_d;
        }
    }
}

/// @brief Batched sparse Grouped Query Attention gathering per-token KV positions (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details Launch as `global = (num_q_heads * 64, batch), local = (64, 1)`.
/// @param[out] out Output buffer `[batch, num_q_heads, head_dim]` (`float`).
/// @param[in] q Query buffer `[batch, num_q_heads, head_dim]` (`float`).
/// @param[in] k_cache Byte-addressed key cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] v_cache Byte-addressed value cache `[max_seq, num_kv_heads, head_dim]`.
/// @param[in] selected_indices Selected KV positions `[batch, max_selected]` (`uint`).
/// @param[in] selected_counts Valid selected counts `[batch]` (`uint`).
/// @param[in] max_selected Stride between per-token rows in `selected_indices`.
/// @param[in] num_q_heads Number of query heads.
/// @param[in] num_kv_heads Number of key/value heads (divides `num_q_heads`).
/// @param[in] head_dim Attention head dimension.
/// @param[in] scale Attention scaling factor.
/// @param[in] kv_type Active KV cache storage format (`0=F32, 1=F16, 2=Q8_0, 3=Q4_0`).
/// @satisfies OCL-002-11
__kernel void herald_gqa_attention_batch_sparse(__global float* out, __global const float* q,
    __global const uchar* k_cache, __global const uchar* v_cache, __global const uint* selected_indices,
    __global const uint* selected_counts, uint max_selected, uint num_q_heads, uint num_kv_heads, uint head_dim,
    float scale, uint kv_type)
{
    uint qh                      = (uint)get_group_id(0);
    uint b                       = (uint)get_group_id(1);
    uint lid                     = (uint)get_local_id(0);
    uint group_size              = num_q_heads / num_kv_heads;
    uint kvh                     = qh / group_size;
    uint count                   = selected_counts[b];
    __global const uint* tok_idx = selected_indices + (size_t)b * (size_t)max_selected;
    size_t q_base                = ((size_t)b * (size_t)num_q_heads + (size_t)qh) * (size_t)head_dim;
    size_t row_bytes             = herald_kv_bytes(kv_type, (size_t)num_kv_heads * (size_t)head_dim);
    size_t head_bytes            = herald_kv_bytes(kv_type, (size_t)head_dim);
    size_t kvh_byte_off          = (size_t)kvh * head_bytes;

    __local float shared_dot[64];
    float running_max   = -FLT_MAX;
    float running_denom = 0.0f;

    if (head_dim == 256u) {
        __global const float4* q4 = (__global const float4*)q;
        float4 q_reg              = q4[(q_base >> 2) + lid];
        float4 acc_reg            = (float4)(0.0f);
        for (uint i = 0u; i < count; ++i) {
            uint pos        = tok_idx[i];
            size_t head_off = (size_t)pos * row_bytes + kvh_byte_off;
            float4 k_vec    = herald_kv_load4_256(k_cache, head_off, lid, kv_type);
            shared_dot[lid] = dot(q_reg, k_vec);
            barrier(CLK_LOCAL_MEM_FENCE);
            for (uint s = 32u; s > 0u; s >>= 1) {
                if (lid < s) {
                    shared_dot[lid] += shared_dot[lid + s];
                }
                barrier(CLK_LOCAL_MEM_FENCE);
            }
            float score   = shared_dot[0] * scale;
            float new_max = (i == 0u) ? score : fmax(running_max, score);
            float rescale = (i == 0u) ? 0.0f : exp(running_max - new_max);
            float w       = exp(score - new_max);
            running_denom = fma(running_denom, rescale, w);
            running_max   = new_max;
            float4 v_vec  = herald_kv_load4_256(v_cache, head_off, lid, kv_type);
            acc_reg       = fma(acc_reg, (float4)(rescale), (float4)(w)*v_vec);
        }
        float inv_d                                  = (running_denom > 0.0f) ? (1.0f / running_denom) : 0.0f;
        ((__global float4*)out)[(q_base >> 2) + lid] = acc_reg * inv_d;
        return;
    }

    float acc[8];
    for (uint j = 0u; j < 8u; ++j) {
        acc[j] = 0.0f;
    }
    for (uint i = 0u; i < count; ++i) {
        uint pos        = tok_idx[i];
        size_t head_off = (size_t)pos * row_bytes + kvh_byte_off;
        float d_part    = 0.0f;
        for (uint d = lid; d < head_dim; d += 64u) {
            d_part += q[q_base + d] * herald_kv_load_elem(k_cache, head_off, d, kv_type);
        }
        shared_dot[lid] = d_part;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint s = 32u; s > 0u; s >>= 1) {
            if (lid < s) {
                shared_dot[lid] += shared_dot[lid + s];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        float score   = shared_dot[0] * scale;
        float new_max = (i == 0u) ? score : fmax(running_max, score);
        float rescale = (i == 0u) ? 0.0f : exp(running_max - new_max);
        float w       = exp(score - new_max);
        running_denom = fma(running_denom, rescale, w);
        running_max   = new_max;
        for (uint j = 0u; j < 8u; ++j) {
            uint d = lid + j * 64u;
            if (d < head_dim) {
                acc[j] = fma(acc[j], rescale, w * herald_kv_load_elem(v_cache, head_off, d, kv_type));
            }
        }
    }
    float inv_d = (running_denom > 0.0f) ? (1.0f / running_denom) : 0.0f;
    for (uint j = 0u; j < 8u; ++j) {
        uint d = lid + j * 64u;
        if (d < head_dim) {
            out[q_base + d] = acc[j] * inv_d;
        }
    }
}

// ============================================================================
// Native FP16 Projection Kernels (REQ-008, REQ-019, COMP-002, OCL-002)
// ============================================================================

/// @brief Portable OpenCL 1.2 native `F16` matrix-vector product (`REQ-008`, `REQ-019`, `OCL-002`).
/// @param[out] dst Output buffer (`rows` floats).
/// @param[in] weights Row-major `half` weight matrix `[rows, cols]`.
/// @param[in] vec Input activation vector (`cols` floats).
/// @param[in] rows Output row count.
/// @param[in] cols Inner dimension length.
/// @satisfies OCL-002-11
__kernel void herald_matvec_f16(
    __global float* dst, __global const half* weights, __global const float* vec, uint rows, uint cols)
{
    uint r = (uint)get_global_id(0);
    if (r >= rows) {
        return;
    }
    __global const half* row = weights + (size_t)r * (size_t)cols;
    float acc                = 0.0f;
    uint c                   = 0u;
    for (; c + 4u <= cols; c += 4u) {
        float4 w4 = vload_half4(0, row + c);
        float4 x4 = vload4(0, vec + c);
        acc += dot(w4, x4);
    }
    for (; c < cols; ++c) {
        acc = fma(vload_half(0, row + c), vec[c], acc);
    }
    dst[r] = acc;
}

/// @brief Portable OpenCL 1.2 `64x32` LDS-tiled native `F16` batched matrix multiplication (`REQ-008`, `REQ-019`,
/// `OCL-002`).
/// @details Mirrors `herald_matmat_f32` (`As[64][33]`, `Bs[32][33]`, `4x4` register blocking, `local = 128`)
///          to preserve input reuse across large prefill batches while keeping 2x `F16` weight bandwidth savings.
/// @param[out] dst Output buffer (`batch * rows` floats).
/// @param[in] weights Row-major `half` weight matrix `[rows, cols]`.
/// @param[in] mat Input activation matrix (`batch * cols` floats).
/// @param[in] rows Output row count.
/// @param[in] cols Inner dimension length.
/// @param[in] batch Token count.
/// @satisfies OCL-002-11
__kernel void herald_matmat_f16(
    __global float* dst, __global const half* weights, __global const float* mat, uint rows, uint cols, uint batch)
{
    uint wg_r = (uint)get_group_id(0) * 64u;
    uint wg_t = (uint)get_group_id(1) * 32u;
    uint lid  = (uint)get_local_id(0);
    uint tx   = lid & 7u;
    uint ty   = lid >> 3;

    // +1 stride pads 32-float rows to 33 floats, avoiding LDS bank conflicts across lanes.
    __local float As[64][33];
    __local float Bs[32][33];

    float acc[4][4];
#pragma unroll
    for (int i = 0; i < 4; ++i) {
#pragma unroll
        for (int j = 0; j < 4; ++j) {
            acc[i][j] = 0.0f;
        }
    }

    uint lr      = lid >> 1;
    uint lc_half = (lid & 1u) * 16u;
    uint gr      = wg_r + lr;
    uint bt      = lid >> 2;
    uint bc      = (lid & 3u) * 8u;
    uint gt      = wg_t + bt;

    for (uint k_base = 0u; k_base < cols; k_base += 32u) {
        if (gr < rows) {
            __global const half* wp = weights + (size_t)gr * (size_t)cols + k_base + lc_half;
#pragma unroll
            for (uint i = 0u; i < 16u; ++i) {
                As[lr][lc_half + i] = (k_base + lc_half + i < cols) ? vload_half(i, wp) : 0.0f;
            }
        } else {
#pragma unroll
            for (uint i = 0u; i < 16u; ++i) {
                As[lr][lc_half + i] = 0.0f;
            }
        }
        if (gt < batch) {
            __global const float* mp = mat + (size_t)gt * (size_t)cols + k_base + bc;
#pragma unroll
            for (uint i = 0u; i < 8u; ++i) {
                Bs[bt][bc + i] = (k_base + bc + i < cols) ? mp[i] : 0.0f;
            }
        } else {
#pragma unroll
            for (uint i = 0u; i < 8u; ++i) {
                Bs[bt][bc + i] = 0.0f;
            }
        }
        barrier(CLK_LOCAL_MEM_FENCE);

#pragma unroll
        for (uint k = 0u; k < 32u; ++k) {
            float a0 = As[ty * 4u + 0u][k], a1 = As[ty * 4u + 1u][k], a2 = As[ty * 4u + 2u][k],
                  a3 = As[ty * 4u + 3u][k];
            float b0 = Bs[tx * 4u + 0u][k], b1 = Bs[tx * 4u + 1u][k], b2 = Bs[tx * 4u + 2u][k],
                  b3  = Bs[tx * 4u + 3u][k];
            acc[0][0] = fma(a0, b0, acc[0][0]);
            acc[0][1] = fma(a0, b1, acc[0][1]);
            acc[0][2] = fma(a0, b2, acc[0][2]);
            acc[0][3] = fma(a0, b3, acc[0][3]);
            acc[1][0] = fma(a1, b0, acc[1][0]);
            acc[1][1] = fma(a1, b1, acc[1][1]);
            acc[1][2] = fma(a1, b2, acc[1][2]);
            acc[1][3] = fma(a1, b3, acc[1][3]);
            acc[2][0] = fma(a2, b0, acc[2][0]);
            acc[2][1] = fma(a2, b1, acc[2][1]);
            acc[2][2] = fma(a2, b2, acc[2][2]);
            acc[2][3] = fma(a2, b3, acc[2][3]);
            acc[3][0] = fma(a3, b0, acc[3][0]);
            acc[3][1] = fma(a3, b1, acc[3][1]);
            acc[3][2] = fma(a3, b2, acc[3][2]);
            acc[3][3] = fma(a3, b3, acc[3][3]);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    for (uint i = 0u; i < 4u; ++i) {
        uint r = wg_r + ty * 4u + i;
        if (r < rows) {
            for (uint j = 0u; j < 4u; ++j) {
                uint t = wg_t + tx * 4u + j;
                if (t < batch) {
                    dst[(size_t)t * (size_t)rows + (size_t)r] = acc[i][j];
                }
            }
        }
    }
}
