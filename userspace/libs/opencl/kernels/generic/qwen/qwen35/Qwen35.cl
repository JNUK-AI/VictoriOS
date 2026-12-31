/// @file
/// @brief Qwen3.5-4B model-specific OpenCL C 1.2 kernels (`REQ-007`, `REQ-008`, `REQ-009`, `REQ-010`, `REQ-011`,
/// `OCL-002`, `OCL-005`).
/// @details Implements Gated DeltaNet preparation, causal conv1d + SiLU, gated RMSNorm, fused residual
///          add + RMSNorm, and zero-copy speculative rollback snapshot kernels under `generic/qwen/qwen35/`.

/// @brief De-interleaves paired `[first_g, second_g]` groups into two contiguous buffers (`REQ-009`, `OCL-002`).
/// @details Splits `src` of layout `[num_groups, 2, half_width]` into `first_out` and `second_out`
///          each of shape `[num_groups, half_width]`. Used to separate Qwen3.5 query/gate projections.
///          Dispatched as a 1D NDRange of `num_groups * half_width` work-items.
/// @param[out] first_out First half output buffer of length `num_groups * half_width` floats.
/// @param[out] second_out Second half output buffer of length `num_groups * half_width` floats.
/// @param[in] src Interleaved input buffer of length `num_groups * 2 * half_width` floats.
/// @param[in] num_groups Number of interleaved groups (typically `num_q_heads`).
/// @param[in] half_width Number of floats per half-group (typically `head_dim`).
/// @satisfies OCL-002-06
__kernel void herald_split_interleaved(
    __global float* first_out, __global float* second_out, __global const float* src, uint num_groups, uint half_width)
{
    uint gid   = (uint)get_global_id(0);
    uint total = num_groups * half_width;
    if (gid >= total) {
        return;
    }
    uint g          = gid / half_width;
    uint i          = gid % half_width;
    uint src_base   = (2u * g) * half_width;
    first_out[gid]  = src[src_base + i];
    second_out[gid] = src[src_base + half_width + i];
}

/// @brief Applies per-head RMS normalisation sharing one weight vector across heads (`REQ-009`, `OCL-002`).
/// @details Used for Qwen3.5 Q/K head norms before RoPE. Launch as `global = num_heads * 64, local = 64`
///          (one 64-lane workgroup per head). Uses `shared[64]` LDS for the sum-of-squares reduction.
/// @param[out] dst Output buffer of shape `[num_heads, head_dim]` floats (can alias `src`).
/// @param[in] src Input buffer of shape `[num_heads, head_dim]` floats.
/// @param[in] weight Shared per-dimension scale vector of length `head_dim` floats.
/// @param[in] num_heads Number of attention heads.
/// @param[in] head_dim Elements per head.
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @satisfies OCL-002-06
__kernel void herald_head_rms_norm(__global float* dst, __global const float* src, __global const float* weight,
    uint num_heads, uint head_dim, float eps)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads) {
        return;
    }
    uint lid  = (uint)get_local_id(0);
    uint base = h * head_dim;
    __local float shared[64];

    float sum_sq = 0.0f;
    for (uint i = lid; i < head_dim; i += 64u) {
        float v = src[base + i];
        sum_sq += v * v;
    }
    shared[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 32u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            shared[lid] += shared[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float inv_rms = 1.0f / sqrt(shared[0] / (float)head_dim + eps);
    for (uint i = lid; i < head_dim; i += 64u) {
        dst[base + i] = src[base + i] * inv_rms * weight[i];
    }
}

/// @brief Fused per-head RMSNorm and sigmoid gating `dst = rmsNorm(src, weight) * sigmoid(gate)` (`REQ-008`, `REQ-019`,
/// `OCL-002`).
/// @details Eliminates the back-to-back `headRmsNorm` + `sigmoidMul` dispatch pair on Gated DeltaNet layers.
/// @param[out] dst Output buffer (`num_heads * head_dim` floats; can alias `src`).
/// @param[in] src Input activation buffer (`num_heads * head_dim` floats).
/// @param[in] gate Pre-sigmoid gate buffer (`num_heads * head_dim` floats).
/// @param[in] weight Per-head RMSNorm gamma (`head_dim` floats).
/// @param[in] num_heads Number of heads (including batch multiplier).
/// @param[in] head_dim Elements per head.
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @param[in] gate_offset Starting float element offset inside `gate`.
/// @param[in] gate_row_stride Optional per-token row stride in `gate` (`0` = contiguous).
/// @param[in] heads_per_token Heads per token when `gate_row_stride > 0`.
/// @satisfies OCL-002-06
__kernel void herald_head_rms_norm_sigmoid_mul(__global float* dst, __global const float* src,
    __global const float* gate, __global const float* weight, uint num_heads, uint head_dim, float eps,
    uint gate_offset, uint gate_row_stride, uint heads_per_token)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads) {
        return;
    }
    uint lid      = (uint)get_local_id(0);
    size_t base   = (size_t)h * (size_t)head_dim;
    size_t g_base = (gate_row_stride > 0u && heads_per_token > 0u)
        ? ((size_t)(h / heads_per_token) * (size_t)gate_row_stride + (size_t)gate_offset
              + (size_t)(h % heads_per_token) * (size_t)head_dim)
        : ((size_t)gate_offset + base);
    __local float shared[64];

    float sum_sq = 0.0f;
    for (uint i = lid; i < head_dim; i += 64u) {
        float v = src[base + i];
        sum_sq += v * v;
    }
    shared[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 32u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            shared[lid] += shared[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float inv_rms = 1.0f / sqrt(shared[0] / (float)head_dim + eps);
    for (uint i = lid; i < head_dim; i += 64u) {
        float sig     = 1.0f / (1.0f + exp(-gate[g_base + i]));
        dst[base + i] = src[base + i] * inv_rms * weight[i] * sig;
    }
}

/// @brief Applies elementwise sigmoid gating `dst[i] = a[i] * sigmoid(gate[i])` (`REQ-009`, `OCL-002`).
/// @details Used to gate Qwen3.5 full-attention outputs before the output projection. Dispatched as
///          a 1D NDRange with `global_work_size >= count`.
/// @param[out] dst Output buffer of length `count` floats (can alias `a`).
/// @param[in] a Input activation buffer of length `count` floats.
/// @param[in] gate Pre-sigmoid gate buffer of length `count` floats.
/// @param[in] count Number of float elements to gate.
/// @satisfies OCL-002-06
__kernel void herald_sigmoid_mul(__global float* dst, __global const float* a, __global const float* gate, uint count)
{
    uint i = (uint)get_global_id(0);
    if (i < count) {
        float sig = 1.0f / (1.0f + exp(-gate[i]));
        dst[i]    = a[i] * sig;
    }
}

/// @brief Executes one step of depthwise causal 1D convolution followed by SiLU (`REQ-009`, `OCL-002`).
/// @details Advances the sliding `conv_state` window of width `kernel_size - 1` per channel, computes
///          the causal dot product against `weights[c, 0..kernel_size)`, and emits `silu(acc)`.
///          Dispatched as a 1D NDRange of `conv_dim` work-items (one work-item per channel).
/// @param[out] out Output vector of length `conv_dim` floats.
/// @param[in,out] conv_state Per-channel ring/shift buffer of shape `[conv_dim, kernel_size - 1]`.
/// @param[in] input Current token input vector of length `conv_dim` floats.
/// @param[in] weights Depthwise convolution weights of shape `[conv_dim, kernel_size]`.
/// @param[in] conv_dim Number of independent convolution channels.
/// @param[in] kernel_size Convolution kernel width (`>= 2`; typically `4` for Qwen3.5).
/// @satisfies OCL-002-06
/// @satisfies OCL-002-19
__kernel void herald_causal_conv1d_silu(__global float* out, __global float* conv_state, __global const float* input,
    __global const float* weights, uint conv_dim, uint kernel_size)
{
    uint c = (uint)get_global_id(0);
    if (c >= conv_dim) {
        return;
    }
    // OCL-002-19. OpenCL 1.2 section 6.12.7 gives vload3 and vstore3 a packed stride of three.
    float x = input[c];
    if (kernel_size == 4u) {
        float3 history = vload3(c, conv_state);
        float4 taps    = vload4(c, weights);
        // Keep the original accumulation order. Each channel owns its three samples.
        float sum = 0.0f;
        sum += history.x * taps.x;
        sum += history.y * taps.y;
        sum += history.z * taps.z;
        sum += x * taps.w;
        vstore3((float3)(history.y, history.z, x), c, conv_state);
        out[c] = sum / (1.0f + exp(-sum));
        return;
    }
    uint state_width = kernel_size - 1u;
    size_t s_base    = (size_t)c * (size_t)state_width;
    size_t w_base    = (size_t)c * (size_t)kernel_size;

    float acc = 0.0f;
    for (uint k = 0u; k < state_width; ++k) {
        acc += conv_state[s_base + k] * weights[w_base + k];
    }
    acc += x * weights[w_base + state_width];

    // Shift history left by one slot and append current sample as the newest tap.
    for (uint k = 0u; k + 1u < state_width; ++k) {
        conv_state[s_base + k] = conv_state[s_base + k + 1u];
    }
    conv_state[s_base + state_width - 1u] = x;

    out[c] = acc / (1.0f + exp(-acc));
}

/// @brief Prepares normalised Q/K, raw V, decay, and beta parameters for Gated DeltaNet (`REQ-009`, `OCL-002`).
/// @details Maps value heads to key heads cyclically (`kh = vh % num_k_heads`, matching Qwen3.5's
///          `llama.cpp`/GGUF tiling), L2-normalises Q (scaled by `1 / sqrt(state_dim)`) and K with
///          `eps` stability, computes `decay = exp(ssm_a[vh] * softplus(alpha_raw[vh] + dt_bias[vh]))`,
///          and computes `beta = sigmoid(beta_raw[vh])`. Launch as `global = num_v_heads * 64, local = 64`.
/// @param[out] q_out Normalised, scaled query vectors of shape `[num_v_heads, state_dim]`.
/// @param[out] k_out Normalised key vectors of shape `[num_v_heads, state_dim]`.
/// @param[out] v_out Value vectors copied per head of shape `[num_v_heads, state_dim]`.
/// @param[out] decay_out Per-head multiplicative state decay factor of length `num_v_heads`.
/// @param[out] beta_out Per-head delta-rule learning rate of length `num_v_heads`.
/// @param[in] conv_qkv Concatenated `[Q, K, V]` output of causal conv1d (`2 * num_k_heads * state_dim + num_v_heads *
/// state_dim`).
/// @param[in] alpha_raw Raw per-head alpha projection of length `num_v_heads`.
/// @param[in] beta_raw Raw per-head beta projection of length `num_v_heads`.
/// @param[in] dt_bias Learned per-head softplus bias of length `num_v_heads`.
/// @param[in] ssm_a Learned per-head negative log-decay multiplier of length `num_v_heads`.
/// @param[in] num_k_heads Number of key/query heads before cyclic tiling.
/// @param[in] num_v_heads Number of value/state heads.
/// @param[in] state_dim Vector dimension per head (`S`).
/// @param[in] eps Small positive epsilon inside L2-norm square root.
/// @param[in] alpha_offset Starting float element offset inside `alpha_raw`.
/// @satisfies OCL-002-06
__kernel void herald_deltanet_prepare(__global float* q_out, __global float* k_out, __global float* v_out,
    __global float* decay_out, __global float* beta_out, __global const float* conv_qkv,
    __global const float* alpha_raw, __global const float* beta_raw, __global const float* dt_bias,
    __global const float* ssm_a, uint num_k_heads, uint num_v_heads, uint state_dim, float eps, uint alpha_offset)
{
    uint vh = (uint)get_group_id(0);
    if (vh >= num_v_heads) {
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

    __local float shared_q[64];
    __local float shared_k[64];

    float q_sq = 0.0f;
    float k_sq = 0.0f;
    for (uint d = lid; d < state_dim; d += 64u) {
        float qv = conv_qkv[q_src_base + d];
        float kv = conv_qkv[k_src_base + d];
        q_sq += qv * qv;
        k_sq += kv * kv;
    }
    shared_q[lid] = q_sq;
    shared_k[lid] = k_sq;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 32u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            shared_q[lid] += shared_q[lid + offset];
            shared_k[lid] += shared_k[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float q_scale = 1.0f / sqrt((float)state_dim);
    float q_inv   = q_scale / sqrt(shared_q[0] + eps);
    float k_inv   = 1.0f / sqrt(shared_k[0] + eps);

    for (uint d = lid; d < state_dim; d += 64u) {
        q_out[dst_base + d] = conv_qkv[q_src_base + d] * q_inv;
        k_out[dst_base + d] = conv_qkv[k_src_base + d] * k_inv;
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

/// @brief Applies per-head RMSNorm fused with SiLU gating (`REQ-009`, `OCL-002`).
/// @details Computes `dst = rms_norm(src, weight, eps) * silu(gate)` per head in a single pass.
///          Launch as `global = num_heads * 64, local = 64`.
/// @param[out] dst Output tensor of shape `[num_heads, head_dim]` floats.
/// @param[in] src Input tensor of shape `[num_heads, head_dim]` floats.
/// @param[in] weight Shared per-dimension scale vector of length `head_dim` floats.
/// @param[in] gate Pre-SiLU gate tensor of shape `[num_heads, head_dim]` floats.
/// @param[in] num_heads Number of heads.
/// @param[in] head_dim Elements per head.
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @satisfies OCL-002-06
__kernel void herald_gated_rms_norm_silu(__global float* dst, __global const float* src, __global const float* weight,
    __global const float* gate, uint num_heads, uint head_dim, float eps)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads) {
        return;
    }
    uint lid  = (uint)get_local_id(0);
    uint base = h * head_dim;
    __local float shared[64];

    float sum_sq = 0.0f;
    for (uint i = lid; i < head_dim; i += 64u) {
        float v = src[base + i];
        sum_sq += v * v;
    }
    shared[lid] = sum_sq;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 32u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            shared[lid] += shared[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float inv_rms = 1.0f / sqrt(shared[0] / (float)head_dim + eps);
    for (uint i = lid; i < head_dim; i += 64u) {
        float g       = gate[base + i];
        float silu_g  = g / (1.0f + exp(-g));
        dst[base + i] = src[base + i] * inv_rms * weight[i] * silu_g;
    }
}

/// @brief Fuses in-place residual add `x += residual` with RMSNorm into `norm_out` (`REQ-008`, `REQ-009`, `OCL-002`).
/// @details Eliminates one global memory round-trip between Transformer residual additions and the
///          subsequent layer norm. Launch as `global = 256, local = 256`.
/// @param[out] norm_out Normalised output vector of length `count` floats.
/// @param[in,out] x Running residual stream updated in-place to `x + residual`.
/// @param[in] residual Branch output vector of length `count` floats to accumulate.
/// @param[in] weight Per-element RMSNorm scale vector of length `count` floats.
/// @param[in] count Hidden dimension length.
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @satisfies OCL-002-06
__kernel void herald_add_rms_norm(__global float* norm_out, __global float* x, __global const float* residual,
    __global const float* weight, uint count, float eps)
{
    uint lid = (uint)get_local_id(0);
    __local float shared[256];

    float sum_sq = 0.0f;
    for (uint i = lid; i < count; i += 256u) {
        float v = x[i] + residual[i];
        x[i]    = v;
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

    float inv_rms = 1.0f / sqrt(shared[0] / (float)count + eps);
    for (uint i = lid; i < count; i += 256u) {
        norm_out[i] = x[i] * inv_rms * weight[i];
    }
}

// ============================================================================
// Section 2: Decode GEMV & Fused MLP Primitives

/// @brief Executes one recurrent Gated DeltaNet decode step per head (`REQ-009`, `OCL-002`).
/// @details Updates `state[h]` in-place (`S <- g*S + beta*(v - (g*S)^T k) * k^T`) and writes
///          `out[h] = S^T q`. Launch as `global = num_heads * 128, local = 128`.
///          Uses three paths: specialised `head_dim == 128` LDS path (1 lane per column), generic
///          `head_dim <= 256` LDS-cached path, and a global-memory fallback for `head_dim > 256`.
/// @param[out] out Output tensor of shape `[num_heads, head_dim]` floats.
/// @param[in,out] state Recurrent state tensor of shape `[num_heads, head_dim, head_dim]` floats.
/// @param[in] q Query vectors of shape `[num_heads, head_dim]` floats.
/// @param[in] k Key vectors of shape `[num_heads, head_dim]` floats.
/// @param[in] v Value vectors of shape `[num_heads, head_dim]` floats.
/// @param[in] decay Per-head multiplicative decay scalar `g` of length `num_heads`.
/// @param[in] beta Per-head delta-rule learning rate scalar of length `num_heads`.
/// @param[in] num_heads Number of value/state heads.
/// @param[in] head_dim Square state matrix dimension per head (`S`).
/// @satisfies OCL-002-06
__kernel void herald_gated_deltanet_step(__global float* out, __global float* state, __global const float* q,
    __global const float* k, __global const float* v, __global const float* decay, __global const float* beta,
    uint num_heads, uint head_dim)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads) {
        return;
    }
    uint lid      = (uint)get_local_id(0);
    float g       = decay[h];
    float b       = beta[h];
    uint vec_base = h * head_dim;
    uint s_base   = h * head_dim * head_dim;

    __local float k_loc[256];
    __local float q_loc[256];

    if (head_dim == 128u) {
        // Cache k and q once in LDS so all 128 column lanes broadcast them without redundant global reads.
        k_loc[lid] = k[vec_base + lid];
        q_loc[lid] = q[vec_base + lid];
        barrier(CLK_LOCAL_MEM_FENCE);

        float pred = 0.0f;
        for (uint i = 0u; i < 128u; ++i) {
            pred = fma(state[s_base + i * 128u + lid] * g, k_loc[i], pred);
        }
        float b_err = b * (v[vec_base + lid] - pred);
        float acc   = 0.0f;
        for (uint i = 0u; i < 128u; ++i) {
            uint s_idx   = s_base + i * 128u + lid;
            float s_new  = fma(state[s_idx], g, b_err * k_loc[i]);
            state[s_idx] = s_new;
            acc          = fma(s_new, q_loc[i], acc);
        }
        out[vec_base + lid] = acc;
        return;
    }

    if (head_dim <= 256u) {
        for (uint i = lid; i < head_dim; i += 128u) {
            k_loc[i] = k[vec_base + i];
            q_loc[i] = q[vec_base + i];
        }
        barrier(CLK_LOCAL_MEM_FENCE);

        for (uint j = lid; j < head_dim; j += 128u) {
            float pred = 0.0f;
            for (uint i = 0u; i < head_dim; ++i) {
                pred = fma(state[s_base + i * head_dim + j] * g, k_loc[i], pred);
            }
            float b_err = b * (v[vec_base + j] - pred);
            float acc   = 0.0f;
            for (uint i = 0u; i < head_dim; ++i) {
                uint s_idx   = s_base + i * head_dim + j;
                float s_new  = fma(state[s_idx], g, b_err * k_loc[i]);
                state[s_idx] = s_new;
                acc          = fma(s_new, q_loc[i], acc);
            }
            out[vec_base + j] = acc;
        }
        return;
    }

    // Fallback for head_dim > 256 reading k/q from global memory.
    for (uint j = lid; j < head_dim; j += 128u) {
        float pred = 0.0f;
        for (uint i = 0u; i < head_dim; ++i) {
            pred = fma(state[s_base + i * head_dim + j] * g, k[vec_base + i], pred);
        }
        float b_err = b * (v[vec_base + j] - pred);
        float acc   = 0.0f;
        for (uint i = 0u; i < head_dim; ++i) {
            uint s_idx   = s_base + i * head_dim + j;
            float s_new  = fma(state[s_idx], g, b_err * k[vec_base + i]);
            state[s_idx] = s_new;
            acc          = fma(s_new, q[vec_base + i], acc);
        }
        out[vec_base + j] = acc;
    }
}

/// @brief Fuses batched in-place residual add `x += residual` with RMSNorm (`REQ-009`, `OCL-002`).
/// @details Launch as `global = batch * 256, local = 256` (one workgroup per token row).
/// @param[out] norm_out Normalised output tensor `[batch, count]` floats.
/// @param[in,out] x Running residual tensor `[batch, count]` updated in-place to `x + residual`.
/// @param[in] residual Branch output tensor `[batch, count]` floats.
/// @param[in] weight Shared per-element scale vector of length `count` floats.
/// @param[in] count Hidden dimension length per token.
/// @param[in] eps Small positive epsilon preventing division by zero.
/// @satisfies OCL-002-06
__kernel void herald_add_rms_norm_batch(__global float* norm_out, __global float* x, __global const float* residual,
    __global const float* weight, uint count, float eps)
{
    uint b      = (uint)get_group_id(0);
    uint lid    = (uint)get_local_id(0);
    size_t base = (size_t)b * (size_t)count;
    __local float shared[256];
    float sum_sq = 0.0f;
    for (uint i = lid; i < count; i += 256u) {
        float v     = x[base + i] + residual[base + i];
        x[base + i] = v;
        sum_sq      = fma(v, v, sum_sq);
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
        norm_out[base + i] = x[base + i] * inv * weight[i];
    }
}

/// @brief Runs batched causal depthwise 1D convolution with SiLU sequentially per channel (`REQ-009`, `OCL-002`).
/// @details Dispatched as a 1D NDRange of `conv_dim` work-items (one lane per independent channel).
///          Includes a register-shifted fast path for `kernel_size == 4` (Qwen3.5 default) that keeps
///          the 3-tap history window and 4 filter weights in registers across the entire batch.
/// @param[out] out Output tensor `[batch, conv_dim]` floats.
/// @param[in,out] conv_state Per-channel state window `[conv_dim, kernel_size - 1]`.
/// @param[in] input Input tensor `[batch, conv_dim]` floats.
/// @param[in] weights Depthwise convolution weights `[conv_dim, kernel_size]`.
/// @param[in] conv_dim Number of independent convolution channels.
/// @param[in] kernel_size Convolution width (`>= 2`; fast path for `4`).
/// @param[in] batch Number of tokens to step through sequentially.
/// @param[in] input_stride Optional source row stride in floats (`0` = `conv_dim`).
/// @param[in] input_offset Optional source column offset in floats.
/// @satisfies OCL-002-16
__kernel void herald_causal_conv1d_silu_batch(__global float* out, __global float* conv_state,
    __global const float* input, __global const float* weights, uint conv_dim, uint kernel_size, uint batch,
    uint input_stride, uint input_offset)
{
    uint c = (uint)get_global_id(0);
    if (c >= conv_dim) {
        return;
    }
    uint eff_stride  = (input_stride > 0u) ? input_stride : conv_dim;
    uint state_width = kernel_size - 1u;
    size_t s_base    = (size_t)c * (size_t)state_width;
    size_t w_base    = (size_t)c * (size_t)kernel_size;

    if (kernel_size == 4u) {
        // Keep the 3-element ring state and 4 filter taps in registers across the whole batch.
        float s0 = conv_state[s_base + 0u];
        float s1 = conv_state[s_base + 1u];
        float s2 = conv_state[s_base + 2u];
        float w0 = weights[w_base + 0u];
        float w1 = weights[w_base + 1u];
        float w2 = weights[w_base + 2u];
        float w3 = weights[w_base + 3u];
        for (uint t = 0u; t < batch; ++t) {
            size_t out_idx = (size_t)t * (size_t)conv_dim + (size_t)c;
            size_t in_idx  = (size_t)t * (size_t)eff_stride + (size_t)input_offset + (size_t)c;
            float x        = input[in_idx];
            float acc      = fma(s0, w0, fma(s1, w1, fma(s2, w2, x * w3)));
            s0             = s1;
            s1             = s2;
            s2             = x;
            out[out_idx]   = acc / (1.0f + exp(-acc));
        }
        conv_state[s_base + 0u] = s0;
        conv_state[s_base + 1u] = s1;
        conv_state[s_base + 2u] = s2;
        return;
    }

    for (uint t = 0u; t < batch; ++t) {
        size_t out_idx = (size_t)t * (size_t)conv_dim + (size_t)c;
        size_t in_idx  = (size_t)t * (size_t)eff_stride + (size_t)input_offset + (size_t)c;
        float x        = input[in_idx];
        float acc      = 0.0f;
        for (uint k = 0u; k < state_width; ++k) {
            acc = fma(conv_state[s_base + k], weights[w_base + k], acc);
        }
        acc = fma(x, weights[w_base + state_width], acc);
        for (uint k = 0u; k + 1u < state_width; ++k) {
            conv_state[s_base + k] = conv_state[s_base + k + 1u];
        }
        conv_state[s_base + state_width - 1u] = x;
        out[out_idx]                          = acc / (1.0f + exp(-acc));
    }
}

/// @brief Batched causal depthwise 1D convolution + SiLU saving rollback snapshots (`REQ-009`, `OCL-002`).
/// @details Eliminates per-token `clEnqueueCopyBuffer` slicing during MTP speculative verification.
///          Dispatched as a 1D NDRange of `conv_dim` work-items. Writes the rolling state after
///          token `t < batch - 1` directly into `snap0..snap6` (`2 <= batch <= 8`).
/// @param[out] out Output tensor `[batch, conv_dim]` floats.
/// @param[in,out] conv_state Per-channel rolling state window `[conv_dim, kernel_size - 1]`.
/// @param[in] input Input tensor `[batch, conv_dim]` floats.
/// @param[in] weights Depthwise convolution weights `[conv_dim, kernel_size]`.
/// @param[out] snap0 Rollback snapshot buffer after token `0` (same size as `conv_state`).
/// @param[out] snap1 Rollback snapshot buffer after token `1` (used when `batch >= 3`; can alias `snap0` otherwise).
/// @param[out] snap2 Rollback snapshot buffer after token `2` (used when `batch >= 4`; can alias `snap0` otherwise).
/// @param[out] snap3 Rollback snapshot buffer after token `3` (used when `batch >= 5`; can alias `snap0` otherwise).
/// @param[out] snap4 Rollback snapshot buffer after token `4` (used when `batch >= 6`; can alias `snap0` otherwise).
/// @param[out] snap5 Rollback snapshot buffer after token `5` (used when `batch >= 7`; can alias `snap0` otherwise).
/// @param[out] snap6 Rollback snapshot buffer after token `6` (used when `batch == 8`; can alias `snap0` otherwise).
/// @param[in] conv_dim Number of independent convolution channels.
/// @param[in] kernel_size Convolution width (`>= 2`; fast path for `4`).
/// @param[in] batch Number of tokens (`2 <= batch <= 8`).
/// @param[in] input_stride Optional source row stride in floats (`0` = `conv_dim`).
/// @param[in] input_offset Optional source column offset in floats.
/// @satisfies OCL-002-16
__kernel void herald_causal_conv1d_silu_batch_snap(__global float* out, __global float* conv_state,
    __global const float* input, __global const float* weights, __global float* snap0, __global float* snap1,
    __global float* snap2, __global float* snap3, __global float* snap4, __global float* snap5, __global float* snap6,
    uint conv_dim, uint kernel_size, uint batch, uint input_stride, uint input_offset)
{
    uint c = (uint)get_global_id(0);
    if (c >= conv_dim) {
        return;
    }
    uint eff_stride  = (input_stride > 0u) ? input_stride : conv_dim;
    uint state_width = kernel_size - 1u;
    size_t s_base    = (size_t)c * (size_t)state_width;
    size_t w_base    = (size_t)c * (size_t)kernel_size;

    if (kernel_size == 4u) {
        float s0 = conv_state[s_base + 0u];
        float s1 = conv_state[s_base + 1u];
        float s2 = conv_state[s_base + 2u];
        float w0 = weights[w_base + 0u];
        float w1 = weights[w_base + 1u];
        float w2 = weights[w_base + 2u];
        float w3 = weights[w_base + 3u];
        for (uint t = 0u; t < batch; ++t) {
            size_t out_idx           = (size_t)t * (size_t)conv_dim + (size_t)c;
            size_t in_idx            = (size_t)t * (size_t)eff_stride + (size_t)input_offset + (size_t)c;
            float x                  = input[in_idx];
            float acc                = fma(s0, w0, fma(s1, w1, fma(s2, w2, x * w3)));
            s0                       = s1;
            s1                       = s2;
            s2                       = x;
            out[out_idx]             = acc / (1.0f + exp(-acc));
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
            if (snap_dst != (__global float*)0) {
                snap_dst[s_base + 0u] = s0;
                snap_dst[s_base + 1u] = s1;
                snap_dst[s_base + 2u] = s2;
            }
        }
        conv_state[s_base + 0u] = s0;
        conv_state[s_base + 1u] = s1;
        conv_state[s_base + 2u] = s2;
        return;
    }

    for (uint t = 0u; t < batch; ++t) {
        size_t out_idx = (size_t)t * (size_t)conv_dim + (size_t)c;
        size_t in_idx  = (size_t)t * (size_t)eff_stride + (size_t)input_offset + (size_t)c;
        float x        = input[in_idx];
        float acc      = 0.0f;
        for (uint k = 0u; k < state_width; ++k) {
            acc = fma(conv_state[s_base + k], weights[w_base + k], acc);
        }
        acc = fma(x, weights[w_base + state_width], acc);
        for (uint k = 0u; k + 1u < state_width; ++k) {
            conv_state[s_base + k] = conv_state[s_base + k + 1u];
        }
        conv_state[s_base + state_width - 1u] = x;
        out[out_idx]                          = acc / (1.0f + exp(-acc));
        __global float* snap_dst              = (t == 0u)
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
        if (snap_dst != (__global float*)0) {
            for (uint k = 0u; k < state_width; ++k) {
                snap_dst[s_base + k] = conv_state[s_base + k];
            }
        }
    }
}

/// @brief Batched preparation of Gated DeltaNet Q/K/V, decay, and beta parameters (`REQ-009`, `OCL-002`).
/// @details Launch as `global = (num_v_heads * 64, batch), local = (64, 1)`. Applies cyclic
///          `kh = vh % num_k_heads` tiling, L2 normalisation, `1 / sqrt(state_dim)` query scaling,
///          overflow-clamped softplus decay, and sigmoid beta per `(token, head)`.
/// @param[out] q_out Output tensor `[batch, num_v_heads, state_dim]`.
/// @param[out] k_out Output tensor `[batch, num_v_heads, state_dim]`.
/// @param[out] v_out Output tensor `[batch, num_v_heads, state_dim]`.
/// @param[out] decay_out Output decay scalars `[batch, num_v_heads]`.
/// @param[out] beta_out Output beta scalars `[batch, num_v_heads]`.
/// @param[in] conv_qkv Batched conv1d output `[batch, 2 * num_k_heads * state_dim + num_v_heads * state_dim]`.
/// @param[in] alpha_raw Batched alpha projections `[batch, num_v_heads]`.
/// @param[in] beta_raw Batched beta projections `[batch, num_v_heads]`.
/// @param[in] dt_bias Per-head softplus bias `[num_v_heads]`.
/// @param[in] ssm_a Per-head negative log-decay multiplier `[num_v_heads]`.
/// @param[in] num_k_heads Number of key/query heads before cyclic tiling.
/// @param[in] num_v_heads Number of value/state heads.
/// @param[in] state_dim Vector dimension per head (`S`).
/// @param[in] eps Small positive epsilon inside L2-norm square root.
/// @param[in] ba_stride Optional per-token row stride inside `alpha_raw`/`beta_raw` (`0` = contiguous).
/// @param[in] alpha_offset Optional starting element offset for `alpha_raw`.
/// @param[in] beta_offset Optional starting element offset for `beta_raw`.
/// @satisfies OCL-002-16
__kernel void herald_deltanet_prepare_batch(__global float* q_out, __global float* k_out, __global float* v_out,
    __global float* decay_out, __global float* beta_out, __global const float* conv_qkv,
    __global const float* alpha_raw, __global const float* beta_raw, __global const float* dt_bias,
    __global const float* ssm_a, uint num_k_heads, uint num_v_heads, uint state_dim, float eps, uint ba_stride,
    uint alpha_offset, uint beta_offset)
{
    uint vh           = (uint)get_group_id(0);
    uint t            = (uint)get_group_id(1);
    uint lid          = (uint)get_local_id(0);
    uint kh           = vh % num_k_heads;
    uint k_total      = num_k_heads * state_dim;
    uint v_total      = num_v_heads * state_dim;
    uint qkv_total    = 2u * k_total + v_total;
    size_t t_qkv      = (size_t)t * (size_t)qkv_total;
    size_t t_val      = (size_t)t * (size_t)v_total;
    size_t q_src_base = t_qkv + (size_t)(kh * state_dim);
    size_t k_src_base = t_qkv + (size_t)(k_total + kh * state_dim);
    size_t v_src_base = t_qkv + (size_t)(2u * k_total + vh * state_dim);
    size_t dst_base   = t_val + (size_t)(vh * state_dim);

    __local float shared_q[64];
    __local float shared_k[64];

    float q_sq = 0.0f;
    float k_sq = 0.0f;
    for (uint d = lid; d < state_dim; d += 64u) {
        float qv = conv_qkv[q_src_base + d];
        float kv = conv_qkv[k_src_base + d];
        q_sq     = fma(qv, qv, q_sq);
        k_sq     = fma(kv, kv, k_sq);
    }
    shared_q[lid] = q_sq;
    shared_k[lid] = k_sq;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint offset = 32u; offset > 0u; offset >>= 1) {
        if (lid < offset) {
            shared_q[lid] += shared_q[lid + offset];
            shared_k[lid] += shared_k[lid + offset];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float q_scale = 1.0f / sqrt((float)state_dim);
    float q_inv   = q_scale / sqrt(shared_q[0] + eps);
    float k_inv   = 1.0f / sqrt(shared_k[0] + eps);

    for (uint d = lid; d < state_dim; d += 64u) {
        q_out[dst_base + d] = conv_qkv[q_src_base + d] * q_inv;
        k_out[dst_base + d] = conv_qkv[k_src_base + d] * k_inv;
        v_out[dst_base + d] = conv_qkv[v_src_base + d];
    }

    if (lid == 0u) {
        size_t h_idx     = (size_t)t * (size_t)num_v_heads + (size_t)vh;
        size_t a_idx     = (ba_stride > 0u) ? ((size_t)t * (size_t)ba_stride + (size_t)alpha_offset + (size_t)vh)
                                            : ((size_t)alpha_offset + h_idx);
        size_t b_idx     = (ba_stride > 0u) ? ((size_t)t * (size_t)ba_stride + (size_t)beta_offset + (size_t)vh)
                                            : ((size_t)beta_offset + h_idx);
        float x          = alpha_raw[a_idx] + dt_bias[vh];
        float softplus   = (x > 20.0f) ? x : log1p(exp(x));
        decay_out[h_idx] = exp(ssm_a[vh] * softplus);
        beta_out[h_idx]  = 1.0f / (1.0f + exp(-beta_raw[b_idx]));
    }
}

/// @brief Steps the recurrent Gated DeltaNet state across `batch` tokens per head (`REQ-009`, `OCL-002`).
/// @details Launch as `global = num_heads * 128, local = 128`. One workgroup owns one
///          independent head and steps sequentially through `t = 0..batch-1` so state updates match
///          decode bit-for-bit. Uses LDS caching (`k_loc`, `q_loc`) for `head_dim == 128`.
/// @param[out] out Output tensor `[batch, num_heads, head_dim]` floats.
/// @param[in,out] state Recurrent state tensor `[num_heads, head_dim, head_dim]` floats.
/// @param[in] q Query tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] k Key tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] v Value tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] decay Decay scalars `[batch, num_heads]` floats.
/// @param[in] beta Beta scalars `[batch, num_heads]` floats.
/// @param[in] num_heads Number of value/state heads.
/// @param[in] head_dim Square state matrix dimension per head (`S`).
/// @param[in] batch Number of tokens to process sequentially.
/// @satisfies OCL-002-16
__kernel void herald_gated_deltanet_batch(__global float* out, __global float* state, __global const float* q,
    __global const float* k, __global const float* v, __global const float* decay, __global const float* beta,
    uint num_heads, uint head_dim, uint batch)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads) {
        return;
    }
    uint lid       = (uint)get_local_id(0);
    uint vec_total = num_heads * head_dim;
    size_t s_base  = (size_t)h * (size_t)(head_dim * head_dim);

    __local float k_loc[256];
    __local float q_loc[256];

    if (head_dim == 128u) {
        for (uint t = 0u; t < batch; ++t) {
            size_t vec_base = (size_t)t * (size_t)vec_total + (size_t)(h * 128u);
            size_t h_idx    = (size_t)t * (size_t)num_heads + (size_t)h;
            float g         = decay[h_idx];
            float b         = beta[h_idx];
            k_loc[lid]      = k[vec_base + lid];
            q_loc[lid]      = q[vec_base + lid];
            barrier(CLK_LOCAL_MEM_FENCE);

            float pred = 0.0f;
            for (uint i = 0u; i < 128u; ++i) {
                pred = fma(state[s_base + i * 128u + lid] * g, k_loc[i], pred);
            }
            float b_err = b * (v[vec_base + lid] - pred);
            float acc   = 0.0f;
            for (uint i = 0u; i < 128u; ++i) {
                size_t s_idx = s_base + i * 128u + lid;
                float s_new  = fma(state[s_idx], g, b_err * k_loc[i]);
                state[s_idx] = s_new;
                acc          = fma(s_new, q_loc[i], acc);
            }
            out[vec_base + lid] = acc;
            // Prevent next token step from overwriting k_loc/q_loc while lanes finish the dot product.
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        return;
    }

    for (uint t = 0u; t < batch; ++t) {
        size_t vec_base = (size_t)t * (size_t)vec_total + (size_t)(h * head_dim);
        size_t h_idx    = (size_t)t * (size_t)num_heads + (size_t)h;
        float g         = decay[h_idx];
        float b         = beta[h_idx];
        for (uint j = lid; j < head_dim; j += 128u) {
            float pred = 0.0f;
            for (uint i = 0u; i < head_dim; ++i) {
                pred = fma(state[s_base + i * head_dim + j] * g, k[vec_base + i], pred);
            }
            float b_err = b * (v[vec_base + j] - pred);
            float acc   = 0.0f;
            for (uint i = 0u; i < head_dim; ++i) {
                size_t s_idx = s_base + i * head_dim + j;
                float s_new  = fma(state[s_idx], g, b_err * k[vec_base + i]);
                state[s_idx] = s_new;
                acc          = fma(s_new, q[vec_base + i], acc);
            }
            out[vec_base + j] = acc;
        }
    }
}

/// @brief Steps Gated DeltaNet across `batch` tokens and saves rollback snapshots (`REQ-009`, `OCL-002`).
/// @details Launch as `global = num_heads * 128, local = 128`. Keeps the entire state
///          update on-device without per-token `clEnqueueCopyBuffer` slicing (`2 <= batch <= 8`).
/// @param[out] out Output tensor `[batch, num_heads, head_dim]` floats.
/// @param[in,out] state Recurrent state tensor `[num_heads, head_dim, head_dim]` floats.
/// @param[in] q Query tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] k Key tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] v Value tensor `[batch, num_heads, head_dim]` floats.
/// @param[in] decay Decay scalars `[batch, num_heads]` floats.
/// @param[in] beta Beta scalars `[batch, num_heads]` floats.
/// @param[out] snap0 Rollback snapshot buffer after token `0` (same size as `state`).
/// @param[out] snap1 Rollback snapshot buffer after token `1` (used when `batch >= 3`; can alias `snap0` otherwise).
/// @param[out] snap2 Rollback snapshot buffer after token `2` (used when `batch >= 4`; can alias `snap0` otherwise).
/// @param[out] snap3 Rollback snapshot buffer after token `3` (used when `batch >= 5`; can alias `snap0` otherwise).
/// @param[out] snap4 Rollback snapshot buffer after token `4` (used when `batch >= 6`; can alias `snap0` otherwise).
/// @param[out] snap5 Rollback snapshot buffer after token `5` (used when `batch >= 7`; can alias `snap0` otherwise).
/// @param[out] snap6 Rollback snapshot buffer after token `6` (used when `batch == 8`; can alias `snap0` otherwise).
/// @param[in] num_heads Number of value/state heads.
/// @param[in] head_dim Square state matrix dimension per head (`S`).
/// @param[in] batch Number of tokens (`2 <= batch <= 8`).
/// @satisfies OCL-002-16
__kernel void herald_gated_deltanet_batch_snap(__global float* out, __global float* state, __global const float* q,
    __global const float* k, __global const float* v, __global const float* decay, __global const float* beta,
    __global float* snap0, __global float* snap1, __global float* snap2, __global float* snap3, __global float* snap4,
    __global float* snap5, __global float* snap6, uint num_heads, uint head_dim, uint batch)
{
    uint h = (uint)get_group_id(0);
    if (h >= num_heads) {
        return;
    }
    uint lid       = (uint)get_local_id(0);
    uint vec_total = num_heads * head_dim;
    size_t s_base  = (size_t)h * (size_t)(head_dim * head_dim);

    __local float k_loc[256];
    __local float q_loc[256];

    if (head_dim == 128u) {
        for (uint t = 0u; t < batch; ++t) {
            size_t vec_base = (size_t)t * (size_t)vec_total + (size_t)(h * 128u);
            size_t h_idx    = (size_t)t * (size_t)num_heads + (size_t)h;
            float g         = decay[h_idx];
            float b         = beta[h_idx];
            k_loc[lid]      = k[vec_base + lid];
            q_loc[lid]      = q[vec_base + lid];
            barrier(CLK_LOCAL_MEM_FENCE);

            float pred = 0.0f;
            for (uint i = 0u; i < 128u; ++i) {
                pred = fma(state[s_base + i * 128u + lid] * g, k_loc[i], pred);
            }
            float b_err              = b * (v[vec_base + lid] - pred);
            float acc                = 0.0f;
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
            // Fuse snapshot write directly into the state-update pass (saves 48 MB extra VRAM read).
            if (snap_dst != (__global float*)0) {
                for (uint i = 0u; i < 128u; ++i) {
                    size_t s_idx    = s_base + i * 128u + lid;
                    float s_new     = fma(state[s_idx], g, b_err * k_loc[i]);
                    state[s_idx]    = s_new;
                    snap_dst[s_idx] = s_new;
                    acc             = fma(s_new, q_loc[i], acc);
                }
            } else {
                for (uint i = 0u; i < 128u; ++i) {
                    size_t s_idx = s_base + i * 128u + lid;
                    float s_new  = fma(state[s_idx], g, b_err * k_loc[i]);
                    state[s_idx] = s_new;
                    acc          = fma(s_new, q_loc[i], acc);
                }
            }
            out[vec_base + lid] = acc;
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        return;
    }

    for (uint t = 0u; t < batch; ++t) {
        size_t vec_base          = (size_t)t * (size_t)vec_total + (size_t)(h * head_dim);
        size_t h_idx             = (size_t)t * (size_t)num_heads + (size_t)h;
        float g                  = decay[h_idx];
        float b                  = beta[h_idx];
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
        for (uint j = lid; j < head_dim; j += 128u) {
            float pred = 0.0f;
            for (uint i = 0u; i < head_dim; ++i) {
                pred = fma(state[s_base + i * head_dim + j] * g, k[vec_base + i], pred);
            }
            float b_err = b * (v[vec_base + j] - pred);
            float acc   = 0.0f;
            for (uint i = 0u; i < head_dim; ++i) {
                size_t s_idx = s_base + i * head_dim + j;
                float s_new  = fma(state[s_idx], g, b_err * k[vec_base + i]);
                state[s_idx] = s_new;
                if (snap_dst != (__global float*)0) {
                    snap_dst[s_idx] = s_new;
                }
                acc = fma(s_new, q[vec_base + i], acc);
            }
            out[vec_base + j] = acc;
        }
    }
}

// ============================================================================
// On-Device Layer-1 PLE & Fused HC Up-Combine Kernels (REQ-008, REQ-019)
// ============================================================================

/// @brief Exact Qwen4 Layer-1 PLE per-stream RMSNorm + signed-sqrt inner-product sigmoid gate (`REQ-019`, `OCL-002`).
/// @param[out] dst_gated Output gated value tensor (`batch * hc_count * hidden_dim` floats).
/// @param[in] res_hc_query Input Hyper-Connection residual query (`batch * hc_count * hidden_dim` floats).
/// @param[in] key_buf Projected PLE key tensor (`batch * hc_count * hidden_dim` floats).
/// @param[in] val_buf Projected PLE value tensor (`batch * hidden_dim` floats).
/// @param[in] key_norm Per-stream RMSNorm weight for key (`hc_count * hidden_dim` floats).
/// @param[in] query_norm Per-stream RMSNorm weight for query (`hc_count * hidden_dim` floats).
/// @param[in] hc_count Hyper-Connection stream count.
/// @param[in] hidden_dim Per-stream hidden dimension.
/// @param[in] eps RMSNorm epsilon.
/// @satisfies OCL-002-16
__kernel void herald_ple_norm_gate(__global float* dst_gated, __global const float* res_hc_query,
    __global const float* key_buf, __global const float* val_buf, __global const float* key_norm,
    __global const float* query_norm, uint hc_count, uint hidden_dim, float eps)
{
    uint s                   = (uint)get_group_id(0);
    uint t                   = (uint)get_group_id(1);
    uint lid                 = (uint)get_local_id(0);
    uint lsz                 = (uint)get_local_size(0);
    size_t off               = ((size_t)t * (size_t)hc_count + (size_t)s) * (size_t)hidden_dim;
    size_t g_off             = (size_t)s * (size_t)hidden_dim;
    __global const float* k  = key_buf + off;
    __global const float* q  = res_hc_query + off;
    __global const float* v  = val_buf + (size_t)t * (size_t)hidden_dim;
    __global const float* kn = key_norm + g_off;
    __global const float* qn = query_norm + g_off;
    __global float* o        = dst_gated + off;

    __local float sk[256];
    __local float sq[256];
    __local float sd[256];
    float ksum = 0.0f;
    float qsum = 0.0f;
    for (uint i = lid; i < hidden_dim; i += lsz) {
        ksum = fma(k[i], k[i], ksum);
        qsum = fma(q[i], q[i], qsum);
    }
    sk[lid] = ksum;
    sq[lid] = qsum;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint d = lsz >> 1; d > 0u; d >>= 1) {
        if (lid < d) {
            sk[lid] += sk[lid + d];
            sq[lid] += sq[lid + d];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float k_inv = rsqrt(sk[0] / (float)hidden_dim + eps);
    float q_inv = rsqrt(sq[0] / (float)hidden_dim + eps);
    float dsum  = 0.0f;
    for (uint i = lid; i < hidden_dim; i += lsz) {
        dsum = fma(k[i] * k_inv * kn[i], q[i] * q_inv * qn[i], dsum);
    }
    sd[lid] = dsum;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint d = lsz >> 1; d > 0u; d >>= 1) {
        if (lid < d) {
            sd[lid] += sd[lid + d];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float scaled = sd[0] * rsqrt((float)hidden_dim);
    float mag    = sqrt(fmax(fabs(scaled), 1e-6f));
    float sgn    = (scaled > 0.0f) ? 1.0f : ((scaled < 0.0f) ? -1.0f : 0.0f);
    float gate   = 1.0f / (1.0f + exp(-(sgn * mag)));
    for (uint i = lid; i < hidden_dim; i += lsz) {
        o[i] = v[i] * gate;
    }
}

/// @brief Applies exact Qwen4 Layer-1 PLE circular depthwise conv1d + SiLU add into `res_hc` (`REQ-019`, `OCL-002`).
/// @param[in,out] res_hc Hyper-Connection residual tensor (`batch * hc_dim` floats).
/// @param[in] gated_val Gated PLE value tensor (`batch * hc_dim` floats).
/// @param[in] conv_in Grouped-RMSNormed `gated_val` (`batch * hc_dim` floats).
/// @param[in,out] conv_ring Circular device ring buffer (`history_len * hc_dim` floats).
/// @param[in] conv_weights Depthwise conv1d weights (`hc_dim * kernel_size` floats).
/// @param[in] hc_dim Total Hyper-Connection dimension (`hc_count * hidden_dim`).
/// @param[in] history_len Ring buffer length (`(kernel_size - 1) * dilation`).
/// @param[in] ring_head Current ring head pointing to the oldest history frame.
/// @param[in] kernel_size Convolution tap count.
/// @param[in] dilation Tap dilation stride.
/// @param[in] batch Token count.
/// @satisfies OCL-002-16
__kernel void herald_ple_circular_conv1d_add(__global float* res_hc, __global const float* gated_val,
    __global const float* conv_in, __global float* conv_ring, __global const float* conv_weights, uint hc_dim,
    uint history_len, uint ring_head, uint kernel_size, uint dilation, uint batch)
{
    uint c = (uint)get_global_id(0);
    if (c >= hc_dim) {
        return;
    }
    __global const float* w = conv_weights + (size_t)c * (size_t)kernel_size;
    for (uint t = 0u; t < batch; ++t) {
        uint head    = (ring_head + t) % history_len;
        float cur_in = conv_in[(size_t)t * (size_t)hc_dim + (size_t)c];
        float acc    = w[kernel_size - 1u] * cur_in;
        for (uint k = 0u; k + 1u < kernel_size; ++k) {
            uint idx = (head + k * dilation) % history_len;
            acc      = fma(conv_ring[(size_t)idx * (size_t)hc_dim + (size_t)c], w[k], acc);
        }
        float silu_acc = acc / (1.0f + exp(-acc));
        res_hc[(size_t)t * (size_t)hc_dim + (size_t)c] += gated_val[(size_t)t * (size_t)hc_dim + (size_t)c] + silu_acc;
        conv_ring[(size_t)head * (size_t)hc_dim + (size_t)c] = cur_in;
    }
}

/// @brief Fused `hc_*_up` (`F16`) projection + `hcCombineStreams` in one pass (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details One thread per output `(hidden_idx, batch_idx)` computes the `hc_count` dot products of
///          size `lo_dim` with zero barriers and 100% lane utilization.
/// @param[out] dst Output combined stream buffer (`batch * hidden_dim` floats).
/// @param[in] res_hc Hyper-Connection residual tensor (`batch * hc_count * hidden_dim` floats).
/// @param[in] up_weights_f16 Row-major `half` up-projection weights `[hc_count * hidden_dim, lo_dim]`.
/// @param[in,out] lo_act Low-rank activation buffer (`batch * lo_stride` floats); trailing `hc_count` logits scaled
/// when `activate_in_place != 0`.
/// @param[in] hc_count Stream count.
/// @param[in] hidden_dim Per-stream hidden dimension.
/// @param[in] lo_dim Active low-rank width.
/// @param[in] lo_stride Row stride of `lo_act`.
/// @param[in] batch Token count.
/// @param[in] activate_in_place Non-zero to fuse `hcActivateLo` in-place while staging `lo_act`.
/// @satisfies OCL-002-16
__kernel void herald_hc_up_combine(__global float* dst, __global const float* res_hc,
    __global const half* up_weights_f16, __global float* lo_act, uint hc_count, uint hidden_dim, uint lo_dim,
    uint lo_stride, uint batch, uint activate_in_place)
{
    uint d = (uint)get_global_id(0);
    uint t = (uint)get_global_id(1);
    if (d >= hidden_dim || t >= batch) {
        return;
    }
    __global float* lo       = lo_act + (size_t)t * (size_t)lo_stride;
    __global const float* rh = res_hc + (size_t)t * (size_t)hc_count * (size_t)hidden_dim;
    float inv_hc             = 1.0f / (float)hc_count;
    if ((activate_in_place != 0u) && (d == 0u)) {
        for (uint c = 0u; c < hc_count; ++c) {
            lo[lo_dim + c] *= inv_hc;
        }
    }
    float sum = 0.0f;
    for (uint s = 0u; s < hc_count; ++s) {
        __global const half* wrow = up_weights_f16 + ((size_t)s * (size_t)hidden_dim + (size_t)d) * (size_t)lo_dim;
        float gate                = 0.0f;
        for (uint j = 0u; j < lo_dim; ++j) {
            float lv = lo[j];
            if (activate_in_place != 0u) {
                lv *= inv_hc;
                lv = lv / (1.0f + exp(-lv));
            }
            gate = fma(vload_half(0, wrow + j), lv, gate);
        }
        float sig = 1.0f / (1.0f + exp(-gate));
        sum       = fma(sig, rh[(size_t)s * (size_t)hidden_dim + (size_t)d], sum);
    }
    // Match herald_hc_combine_streams normalization (mean across hc_count streams, REQ-019).
    dst[(size_t)t * (size_t)hidden_dim + (size_t)d] = sum * inv_hc;
}

/// @brief Computes unweighted mean across `hc_count` Hyper-Connection streams into a strided slice (`REQ-021`,
/// `OCL-002`).
/// @details Taps Qwen4 trunk layers on-device for DFlash2 context injection (`1 / hc_count * sum_s`).
/// @param[out] dst Output buffer (`batch * dst_stride` floats).
/// @param[in] res_hc Input residual tensor (`batch * hc_count * hidden_dim` floats).
/// @param[in] hc_count Number of Hyper-Connection streams.
/// @param[in] hidden_dim Per-stream hidden dimension.
/// @param[in] batch Token count.
/// @param[in] dst_stride Output row stride in floats (`0` means `hidden_dim`).
/// @param[in] dst_offset Starting column offset inside each output row.
/// @satisfies OCL-002-16
__kernel void herald_hc_stream_mean(__global float* dst, __global const float* res_hc, uint hc_count, uint hidden_dim,
    uint batch, uint dst_stride, uint dst_offset)
{
    uint gid   = (uint)get_global_id(0);
    uint total = batch * hidden_dim;
    if (gid >= total) {
        return;
    }
    uint t      = gid / hidden_dim;
    uint d      = gid - t * hidden_dim;
    uint stride = (dst_stride != 0u) ? dst_stride : hidden_dim;
    size_t base = (size_t)t * (size_t)hc_count * (size_t)hidden_dim + (size_t)d;
    float acc   = 0.0f;
    for (uint s = 0u; s < hc_count; ++s) {
        acc += res_hc[base + (size_t)s * (size_t)hidden_dim];
    }
    dst[(size_t)t * (size_t)stride + (size_t)dst_offset + (size_t)d] = acc / (float)hc_count;
}

/// @brief Applies DFlash2 grouped dynamic causal convolution (`REQ-021`, `OCL-002`).
/// @details Matches `build_dflash2_conv`: `dynamic_coeffs` has layout `[block_size, 2, kernel_size, n_groups]`
///          and `base_weights` has layout `[2, kernel_size, hidden_dim]`.
/// @param[out] dst Output buffer (`block_size * hidden_dim` floats).
/// @param[in] hidden Input tensor (`block_size * hidden_dim` floats).
/// @param[in] dynamic_coeffs Dynamic per-group coefficients.
/// @param[in] base_weights Base per-channel weights.
/// @param[in] hidden_dim Hidden dimension (divisible by `group_size`).
/// @param[in] block_size Token count in the draft block.
/// @param[in] kernel_size Causal tap count.
/// @param[in] group_size Channels sharing one dynamic coefficient.
/// @param[in] side Side selector (`0` = pre-projection, `1` = post-projection).
/// @satisfies OCL-002-16
__kernel void herald_dflash2_dynamic_conv(__global float* dst, __global const float* hidden,
    __global const float* dynamic_coeffs, __global const float* base_weights, uint hidden_dim, uint block_size,
    uint kernel_size, uint group_size, uint side)
{
    uint d = (uint)get_global_id(0);
    uint t = (uint)get_global_id(1);
    if (d >= hidden_dim || t >= block_size) {
        return;
    }
    uint n_groups = hidden_dim / group_size;
    uint g        = d / group_size;
    uint n_taps   = (kernel_size < block_size) ? kernel_size : block_size;
    float acc     = 0.0f;
    for (uint tap = 0u; tap < n_taps; ++tap) {
        if (t < tap) {
            break;
        }
        float w = base_weights[((size_t)side * (size_t)kernel_size + (size_t)tap) * (size_t)hidden_dim + (size_t)d]
            + dynamic_coeffs[(((size_t)t * 2u + (size_t)side) * (size_t)kernel_size + (size_t)tap) * (size_t)n_groups
                + (size_t)g];
        acc = fma(w, hidden[(size_t)(t - tap) * (size_t)hidden_dim + (size_t)d], acc);
    }
    dst[(size_t)t * (size_t)hidden_dim + (size_t)d] = acc;
}

/// @brief Fused Q split-interleaved, per-head RMSNorm, and partial NeoX RoPE (`REQ-008`, `REQ-019`, `OCL-002`).
/// @details Eliminates the `splitInterleaved` -> `headRmsNormRope` global round-trip on full-attention layers.
///          Launch as `global = (num_heads * 64, batch), local = (64, 1)` for `head_dim <= 256`.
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
/// @satisfies OCL-002-17
__kernel void herald_q_split_norm_rope(__global float* q_out, __global float* q_gate_out, __global const float* q_full,
    __global const float* q_norm_weight, uint num_heads, uint head_dim, uint pos_start, float freq_base, uint rope_dim,
    float eps)
{
    uint h   = (uint)get_group_id(0);
    uint t   = (uint)get_group_id(1);
    uint lid = (uint)get_local_id(0);
    if (h >= num_heads) {
        return;
    }
    size_t dst_base = ((size_t)t * (size_t)num_heads + (size_t)h) * (size_t)head_dim;
    size_t src_base = dst_base * 2u;
    __local float sum_buf[64];
    __local float tmp[256];

    float sum_sq = 0.0f;
    for (uint i = lid; i < head_dim; i += 64u) {
        float qv                 = q_full[src_base + i];
        q_gate_out[dst_base + i] = q_full[src_base + head_dim + i];
        tmp[i]                   = qv;
        sum_sq                   = fma(qv, qv, sum_sq);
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
        tmp[i] = tmp[i] * inv_rms * q_norm_weight[i];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    uint half_rope = rope_dim >> 1;
    float pos_f    = (float)(pos_start + t);
    for (uint i = lid; i < half_rope; i += 64u) {
        float exponent                  = (float)(2u * i) / (float)rope_dim;
        float theta                     = pos_f / pow(freq_base, exponent);
        float c                         = cos(theta);
        float s                         = sin(theta);
        float x0                        = tmp[i];
        float x1                        = tmp[i + half_rope];
        q_out[dst_base + i]             = x0 * c - x1 * s;
        q_out[dst_base + i + half_rope] = x0 * s + x1 * c;
    }
    for (uint i = rope_dim + lid; i < head_dim; i += 64u) {
        q_out[dst_base + i] = tmp[i];
    }
}
