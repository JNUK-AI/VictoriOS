/// @file TemeraireTiles.cl
/// @brief Portable `OpenCL` 1.2 `C99` kernels for `Temeraire` tile shading and picking resolve.

/// @brief Clamp one scalar float into `[0, 1]` matching CPU `clampLinearUnit`.
/// @param v Input linear value.
/// @return Clamped value in `[0, 1]`.
/// @satisfies TEM-009-04
static float temeraire_clamp_unit(float v)
{
    if (isnan(v) || isinf(v) || (v < 0.0f)) {
        return 0.0f;
    }
    if (v > 1.0f) {
        return 1.0f;
    }
    return v;
}

/// @brief Encode one linear channel into display `sRGB` `8`-bit code value.
/// @param linear Linear-light channel value.
/// @return Quantised `sRGB` byte in `[0, 255]`.
/// @satisfies TEM-009-04
static uchar temeraire_linear_to_srgb8(float linear)
{
    float c   = temeraire_clamp_unit(linear);
    float enc = (c <= 0.0031308f) ? (c * 12.92f) : ((1.055f * pow(c, 1.0f / 2.4f)) - 0.055f);
    float s   = (temeraire_clamp_unit(enc) * 255.0f) + 0.5f;
    return (s >= 255.0f) ? (uchar)255 : (uchar)s;
}

/// @brief Blend premultiplied linear source colour over one destination tile buffer.
/// @param dst Target linear `RGBA` float4 pixel array.
/// @param src Solid premultiplied linear `RGBA` source colour.
/// @param count Total pixel count in `dst`.
/// @satisfies TEM-009-04
__kernel void temeraire_shade_tile2d(__global float4* dst, float4 src, uint count)
{
    uint idx = get_global_id(0);
    if (idx >= count) {
        return;
    }
    float srcA = temeraire_clamp_unit(src.w);
    float invA = 1.0f - srcA;
    float4 cur = dst[idx];
    dst[idx] = (float4)(src.x + (cur.x * invA), src.y + (cur.y * invA), src.z + (cur.z * invA), srcA + (cur.w * invA));
}

/// @brief Resolve nearest covered non-zero-opacity picking ID across `MSAA` samples.
/// @param msaaDepth Reversed-Z depth buffer (`pixelCount * samples`).
/// @param msaaColour Linear colour buffer (`pixelCount * samples`).
/// @param msaaPickId Entity ID buffer (`pixelCount * samples`).
/// @param outPickId Resolved entity ID output (`pixelCount`).
/// @param samples Samples per pixel (`1`, `2`, `4`, or `8`).
/// @param pixelCount Total pixels in output target.
/// @satisfies TEM-009-04
__kernel void temeraire_resolve_pick(__global const float* msaaDepth, __global const float4* msaaColour,
    __global const uint* msaaPickId, __global uint* outPickId, uint samples, uint pixelCount)
{
    uint p = get_global_id(0);
    if (p >= pixelCount) {
        return;
    }
    uint base       = p * samples;
    float bestDepth = -1.0f;
    uint bestId     = 0u;
    for (uint s = 0u; s < samples; ++s) {
        uint idx  = base + s;
        uint sid  = msaaPickId[idx];
        float op  = msaaColour[idx].w;
        float dep = msaaDepth[idx];
        if ((sid != 0u) && (op > 0.0f) && (dep > bestDepth)) {
            bestDepth = dep;
            bestId    = sid;
        }
    }
    outPickId[p] = bestId;
}

/// @brief Encode linear float4 pixels into packed `sRGB` `RGBA8` words.
/// @param src Linear float4 pixel input array.
/// @param dst Packed `RGBA8` output array.
/// @param pixelCount Total pixel count.
/// @satisfies TEM-009-04
__kernel void temeraire_encode_srgb(__global const float4* src, __global uint* dst, uint pixelCount)
{
    uint p = get_global_id(0);
    if (p >= pixelCount) {
        return;
    }
    float4 c = src[p];
    uint r   = (uint)temeraire_linear_to_srgb8(c.x);
    uint g   = (uint)temeraire_linear_to_srgb8(c.y);
    uint b   = (uint)temeraire_linear_to_srgb8(c.z);
    uint a   = (uint)((temeraire_clamp_unit(c.w) * 255.0f) + 0.5f);
    dst[p]   = (a << 24u) | (b << 16u) | (g << 8u) | r;
}
