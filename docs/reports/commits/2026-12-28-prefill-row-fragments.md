# Eight-element rows in Q8_0 prefill

## Executive Summary

Eight neighbouring lanes now load consecutive fragments of a row on gfx1200. A rotation distributes local reads across banks. The change preserves the original matrix product order and half conversions.

## Architecture and behaviour

Four passes cover 64 rows. Each group retains 16384 bytes of local storage. Missing rows and tokens contribute zeros. The inverse rotation recovers fragment p from slot s in row r.

```mermaid
flowchart LR
    A[Packed row] --> B[Eight fragments] --> C[Rotated slots] --> D[Matrix operands]
```

## Mathematical analysis

$$
s = (r + p) \bmod 8,\qquad p = (s-r) \bmod 8
$$

## Quantitative findings

```mermaid
xychart-beta
    title "Cold prefill with 131072 prompt tokens"
    x-axis ["Original", "Revised"]
    y-axis "Tokens per second" 0 --> 2300
    bar [1741.53, 2141.37]
```

## Verification and limits

The model checks the rotation and packed byte bounds. The OpenCL tests cover every partial tile height. The matched dual-device run saved 14.05 s at full context. Median decode changed from 55.06 to 55.26 tokens per second.
