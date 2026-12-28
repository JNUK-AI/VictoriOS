# Ordered expert row sums

## Executive Summary

Each half of a wave computes two expert rows. Only its first lane writes results. Row shifts preserve both output sums while removing general lane permutations and their associated waits on gfx1200.

## Architecture and behaviour

The kernel checks row bounds before reading packed weights. It omits the second sum when only one row remains. The mixing kernel shares the helper after its initial exchange.

```mermaid
flowchart LR
    A[Wave] --> B[Lanes 0 to 15] --> D[Lane 0 stores]
    A --> C[Lanes 16 to 31] --> E[Lane 16 stores]
```

## Mathematical analysis

For each shift $s$ in descending order from eight to one, the contributing lane index $i$ within each half satisfies the identity below. The stored sums retain their addition order.

$$
0 \le i < s \implies i \oplus s = i+s
$$

## Quantitative findings

Offline compilation changed one of 198 kernel entries. Vector register use fell from 51 to 50 per lane. Estimated occupancy stayed at 16 waves.

```mermaid
xychart-beta
    title "General lane permutations per complete wave"
    x-axis ["Before", "After"]
    y-axis "Instructions" 0 --> 8
    bar [8, 0]
```

## Verification and limits

The OpenCL suite passed 36 tests. The model checks both leaders and partial rows. A CPU replay under sanitisers matched 151776 outputs across 39 cases. Actual device performance remains unmeasured.
