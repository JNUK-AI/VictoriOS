# Shared tiles for sparse Q4_0 attention

## Executive Summary

Eight waves share eight selected positions per tile on gfx1200. The kernel reduces barrier frequency and keeps key and value fragments in selection order. Other group sizes retain their calculation.

## Architecture and behaviour

Each position uses 128 four-element vectors. A group consumes only the valid prefix of its last tile. Static local storage grows from 2048 to 16384 bytes per group. For n selected positions the new barrier count is

```mermaid
flowchart LR
    A[Selected positions] --> B[Shared fragments] --> C[Ordered scores] --> D[Online softmax]
```

## Mathematical analysis

$$
B(n) = 2 \left\lceil n / 8 \right\rceil
$$

## Quantitative findings

```mermaid
xychart-beta
    title "Median sparse call on the second device"
    x-axis ["Original", "Revised"]
    y-axis "Milliseconds" 0 --> 26
    bar [24.67, 17.63]
```

## Verification and limits

The OpenCL tests cover packed nibbles, tile ownership and the partial tail. The model bounds each packed read. Two full-context runs averaged 56.22 s against 61.38 s. Decode stalls affected the first long request under both kernel orders. Aggregate throughput remains sensitive to these stalls.
