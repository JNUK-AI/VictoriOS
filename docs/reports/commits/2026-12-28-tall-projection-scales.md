# Attention and recurrent projections on gfx1200

## Executive Summary

The backend selects one dedicated kernel for 8192 × 2048 attention and 12288 × 2048 recurrent projections. A single predicate controls the kernel choice and launch width after buffer validation.

## Architecture and behaviour

Two independent waves process two rows in each group. Four neighbouring lanes share scales. The accumulator retains sixteen ordered products per lane and the existing lane zero reduction.

```mermaid
flowchart LR
    A[Validated shape] --> B[Two waves] --> C[One row per wave]
```

## Mathematical analysis

For lane $l$ and iteration $i$, the original block index determines the first input element. Each row occupies 2176 bytes.

$$
b = \lfloor l/8\rfloor + 4i, \qquad 32b + 4(l \bmod 8) = 4l + 128i
$$

## Quantitative findings

Each lane loads one scale for every four iterations. The other lanes supply the remaining scales.

```mermaid
xychart-beta
    title "Global scale reads per work item"
    x-axis ["Previous", "Shared"]
    y-axis "Scale values" 0 --> 16
    bar [16, 4]
```

These counts describe source operations. Cache behaviour and compiler scheduling determine the actual memory traffic.

## Verification evidence

`TallProjectionDispatch` checks both shapes, adjacent dimensions and absent kernel support. `TallProjectionScales` checks both final rows and input coverage. `TallScaleInv` checks scale ownership.

The isolated snapshot passed `opencl_tests` and offline OpenCL C 1.2 syntax checks for `gfx1200`.
Vanguard checked model traceability and ran the OpenCL SMT script and TLA+ model.
The change implements `OCL-003-23`, `OCL-005-01`, `OCL-005-16`.

## Risks and limits

Host checks cannot establish device timing or numerical equivalence on hardware.
Measure decode throughput and compare device outputs with a reference before claiming a speed increase.
