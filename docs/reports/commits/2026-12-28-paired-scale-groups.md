# Paired scale groups for Q8_0 decode

## Executive Summary

The gfx1200 accumulator processes two adjacent groups of four scales per pass. This schedule overlaps loads in tall and split projections while preserving the order of all sixteen contributions.

## Architecture and behaviour

Each quartet retains its four broadcast selectors. The outer loop unrolls twice for block strides of four and sixteen. For pass p, half h and item j, the product index follows the expression below.

```mermaid
flowchart LR
    A[Sixteen products] --> B[First eight] --> C[Next eight] --> D[Ordered reduction]
```

## Mathematical analysis

$$
i = 8p + 4h + j,\quad p,h \in \{0,1\},\quad 0 \le j < 4
$$

## Quantitative findings

```mermaid
xychart-beta
    title "Median second stage time in the alternating trial"
    x-axis ["Original", "Revised"]
    y-axis "Milliseconds" 0 --> 10
    bar [9.597, 9.539]
```

## Verification and limits

The OpenCL tests check selector order and both block strides. The model checks that flattening each pair preserves the block sequence. Median total time fell from 18.296 to 18.189 ms. Long first stage stalls reversed the mean comparison.
