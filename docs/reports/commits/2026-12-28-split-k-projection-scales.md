# Split-K hyper-connection projections on gfx1200

## Executive Summary

The 260 × 8192 projection now uses the shared accumulator with a stride of sixteen blocks. Other split shapes retain the variable length loop. The kernel rejects incompatible group sizes before the barrier.

## Architecture and behaviour

The new accumulator shares scales between four lanes. Each group assigns 128 work items to one row. All four waves reach the barrier before the final reduction.

```mermaid
flowchart LR
    A[One packed row] --> B[Four wave sums] --> C[One result]
```

## Mathematical analysis

For local index $l$ and iteration $i$, each work item reads four consecutive elements. The last item ends at the row boundary.

$$
b = \lfloor l/8\rfloor + 16i, \qquad 32b + 4(l \bmod 8) = 4l + 512i
$$

## Quantitative findings

Each work item reads four scales and receives the remaining twelve from its neighbours.

```mermaid
xychart-beta
    title "Global scale reads per work item"
    x-axis ["Previous", "Shared"]
    y-axis "Scale values" 0 --> 16
    bar [16, 4]
```

These counts describe source operations. Cache behaviour and compiler scheduling determine the actual memory traffic.

## Verification evidence

`HyperConnectionSplitScales` checks all 8192 input positions and the final packed row. `MixDownScaleInv` checks wave ownership, alignment and bounds. The packed matrix occupies 2263040 bytes.
`SharedProjectionSelectors` checks selector order.

The isolated snapshot passed `opencl_tests` and offline OpenCL C 1.2 syntax checks for `gfx1200`.
Vanguard checked model traceability and ran the OpenCL SMT script and TLA+ model.
The change implements `OCL-005-11`, `OCL-005-16`.

## Risks and limits

Host checks cannot establish device timing or numerical equivalence on hardware.
Measure decode throughput and compare device outputs with a reference before claiming a speed increase.
