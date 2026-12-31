# Accelerate RDNA 4 sub-byte MoE, K-quant, and hyper-connection decode

## Executive Summary

The compute and OpenCL libraries now stage 8 kB sub-4-bit `IQ` magnitude tables in local data share with aligned 16-bit loads.
They widen `Q4_K`, `Q5_K`, `Q2_0`, `IQ4_NL`, and `F16` decode dispatches across RDNA 4 waves.
They also fuse in-place hyper-connection activation into `hcUpCombine`.
These changes cut redundant global-memory gathers and kernel launches during single-token decode while keeping CPU and OpenCL outputs aligned.

## Architecture and behaviour

```mermaid
flowchart LR
    A["hcDown low-rank output"] --> B["Fused in-place hcUpCombine"]
    B --> C["Stage activated lo in LDS"]
    B --> D["Scale trailing stream logits by 1/S"]
    C --> E["Stream-mean hidden output"]
    D --> E
```

## Mathematical analysis

Let $S$ be the stream count, $r$ the low-rank width, $W_{s,d,j}$ the weight tensor, and $u_j$ the raw bottleneck value.
The fused `hcUpCombine` kernel computes activated values and stream-mean output as

$$
y_d = \frac{1}{S}\sum_{s=0}^{S-1}\sigma(g_{s,d})h_{s,d}
$$

## Quantitative findings

```mermaid
xychart-beta
    x-axis ["IQ2_S old", "IQ2_S new", "IQ3_XXS old", "IQ3_XXS new", "IQ3_S old", "IQ3_S new", "Q5_K old", "Q5_K new", "Q4_K old", "Q4_K new"]
    y-axis "gfx1200 decode kernel latency in us" 0 --> 190
    bar [174.8, 88.9, 177.2, 79.7, 145.9, 95.4, 107.6, 95.2, 80.3, 71.8]
```

## Verification and limits

`COMP-001-08`, `OCL-002-16`, `OCL-003-18`, and `OCL-003-19` cover fused hyper-connection activation and launch dispatch.
`OCL-005-01`, `OCL-005-03`, `OCL-005-09`, and `OCL-005-27` cover multi-row K-quant kernels and 8 kB LDS magnitude unpacking.
Both `compute_tests` and all 44 live `gfx1200` `opencl_tests` passed.
Synthetic `IQ3_S` parity stayed below $10^{-6}$ relative error.
Shared-expert `IQ4_NL` projections still convert to half precision outside this change.
