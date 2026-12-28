# Paired output scales on gfx1200

## Executive Summary

The 2048 × 4096 output projection now shares two row scales across four lanes. Each lane still processes the same blocks in the same order. The packed weights retain their original layout.

## Architecture and behaviour

Each lane loads both half precision scales for one of four successive iterations. A permutation broadcasts each pair before the two ordered accumulations.

```mermaid
flowchart LR
    A[Four producers] --> B[Packed row scales] --> C[Two ordered sums]
```

## Mathematical analysis

For lane $l$ and iteration $i$, the producer stays within the same group of eight lanes. The consumer therefore selects its original block.

$$
p = 4\lfloor l/4\rfloor + (i \bmod 4), \qquad b = \lfloor p/8\rfloor + 4i = \lfloor l/8\rfloor + 4i
$$

## Quantitative findings

Each lane previously read two scales in each of 32 iterations. It now reads eight pairs.

```mermaid
xychart-beta
    title "Global scale reads per work item"
    x-axis ["Previous", "Shared"]
    y-axis "Scale values" 0 --> 64
    bar [64, 16]
```

These counts describe source operations. Cache behaviour and compiler scheduling determine the actual memory traffic.

## Verification evidence

`OutputScaleBroadcast` checks 1024 lane and iteration combinations and the final row pair. `OutputScaleInv` checks the permutation and block mapping.

The isolated snapshot passed `opencl_tests` and offline OpenCL C 1.2 syntax checks for `gfx1200`.
Vanguard checked model traceability and ran the OpenCL SMT script and TLA+ model.
The change implements `OCL-005-13`.

## Risks and limits

Host checks cannot establish device timing or numerical equivalence on hardware.
Measure decode throughput and compare device outputs with a reference before claiming a speed increase.
