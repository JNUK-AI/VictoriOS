# Add Zen 3 packed-X Q8_0 GEMM, packed causal attention, and physical-core pool

## Executive Summary

The `compute` library adds a register-blocked `6×16`/`6×8` packed-X AVX2+FMA3 `Q8_0` matrix multiplication kernel (`Zen3GemmKernels.cpp`, `COMP-005-15`).
It also parallelises `ropeBatch`, `headRmsNorm`, `addRmsNormBatch`, and Cody-Waite `exp256` `siluMul` across the worker pool.
An optional `Backend::packedCausalAttention` method performs zero-copy span-aware causal grouped-query attention (`COMP-001-16`, `COMP-005-07`, `COMP-005-10`).
`ThreadPool` now defaults to affinity-aware physical core counts on Linux (`COMP-005-06`).
`Zen3QuantKernels.cpp` restores missing scalar tails for `headDim % 8 != 0` above `2048` tokens and delegates `headDim > 512`.
Dense `Q8_0` throughput rose from `92.3 GF/s` to `444.1 GF/s` at `32768×2048`, `B = 128`.

## Architecture and behaviour

```mermaid
flowchart LR
    Call["Backend::matMatQ80 / packedCausalAttention"] --> Tier{"AmdZen3 tier?"}
    Tier -->|Yes| Pack["Thread-local X panel pack"]
    Pack --> Raw["Raw Q8_0 block decode (6 rows)"]
    Raw --> Micro["Zero-spill 6x16 / 6x8 FMA3 tile"]
    Tier -->|Yes| Attn["In-place query/key norm + RoPE -> 2-pass / online GQA"]
    Tier -->|No| Fall["x86_64::generic / generic fallback"]
```

All Zen 3 kernels compile with `-mavx2 -mfma -mf16c -mtune=znver3` and retain portable `#else` fallbacks.
`CpuBackend::packedCausalAttention` validates buffer aliasing and span-sum overflow before dispatch.
Worker callbacks use stack buffers and guard host allocations inside `noexcept` boundaries.
`ComputeTest` adds `GqaLongSeqNonMultipleOf8Parity` and `PackedCausalAttentionValidationAndLongSpan` (`headDim = 12`, `seqLen = 2052`).

## Mathematical analysis

Let $M_R = 6$ rows, $N_P = 16$ packed tokens, and $K_B = 256$ inner columns.
Decoded rows use a `1056 B` stride to avoid `1 kB` L1d set aliasing.
Tile arithmetic intensity per byte is:

$$
I = \frac{M_R N_P}{2(M_R + N_P)} = \frac{96}{44} \approx 2.18
$$

Observed dense `Q8_0` throughput speedup is:

$$
S = \frac{444.1}{92.3} \approx 4.81\times
$$

## Quantitative findings

```mermaid
xychart-beta
    title "Dense Q8_0 MatMul Throughput on Ryzen 7 5800X (GF/s, B = 128)"
    x-axis ["4096 base", "4096 opt2", "8192 base", "8192 opt2", "32768 base", "32768 opt2"]
    y-axis "Throughput" 0 --> 500
    bar [92.2, 457.6, 92.4, 445.4, 92.3, 444.1]
```

## Verification and limits

- `compute_tests` passed in `1.24 s`, including both new long-sequence parity tests.
- `format` (`553` files), `dag`, `ste100`, `code-standards` (`0` findings), and `doxygen` (`14985` declarations) all passed.
- Pass 2 benchmarks ran under elevated host load (`loadavg 11.3–12.2`).
- Integer `Q8_0 × Q8_0` dot products remain deferred because activation quantisation exceeds the `1e-4` FP32 parity limit.
