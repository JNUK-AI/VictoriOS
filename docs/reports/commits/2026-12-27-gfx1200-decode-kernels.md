# Ordered decode kernels for gfx1200

## Executive Summary

The OpenCL backend now selects specialised kernels for common decode shapes on `gfx1200`. The changes reduce repeated reads and serial work in projections, expert routing and sparse attention. The selector preserves token order and favours earlier pools when scores match.

## Architecture and behaviour

The registry binds the hardware overrides during program creation. The generic profile keeps its original kernels. The matrix wrapper checks the buffer extents before dispatch. The paired output projection accepts exactly 2,048 rows and 4,096 columns.

```mermaid
flowchart LR
    Input[Backend request] --> Check{Profile and dimensions}
    Check -->|Other| Default[General kernel]
    Check -->|Matched| Projection[Paired projection]
    Check -->|Sparse| Select[Parallel pool selection]
    Select --> Score[Ordered score reduction]
    Score --> Combine[Combine partials]
```

The expert kernels reconstruct packed five-bit values before the dot products. The router stores one normalised weight per selected rank. The hyper-connection mixer needs only lane zero. Sparse attention needs the same ordered reduction in every lane.

## Mathematical analysis

Each of eight waves scans 32 entries. Each field of a packed counter holds at most 256 flags before the kernel unpacks it. Let the final radix rank be the remaining tie quota. The prefix counts include greater scores and equal scores separately.

$$
N_i = G_i + \min(E_i,q), \qquad 0 \leq G_i,E_i \leq 256 < 2^{16}
$$

Here the bounds apply within one chunk. The kernel adds earlier chunk totals in separate counters. It appends the incomplete final pool after the selected pools.

## Quantitative findings

The chart compares median dispatch times in microseconds for synthetic scores at 5,319 positions. The first bar series shows the generic selector. The second shows the hardware override.

```mermaid
xychart-beta
    title "Pool selection on the non-display device"
    x-axis ["Random", "Ties", "Zero"]
    y-axis "Microseconds" 0 --> 125
    bar [97.40, 112.84, 116.98]
    bar [8.68, 8.78, 9.56]
```

At 131,074 positions, the median fell from 336.96 to 181.54 µs. The test used four positions per pool and kept 512 complete pools.

## Verification evidence

Vanguard revision `4aaa70e` passed all 21 project gates before packaging. The formal model covers buffer ownership, packed weights, score reduction and stable selection. See `OCL-003-23` and `OCL-005-11` through `OCL-005-15`.

The bounded device comparison covered 47 cases in each of three runs. Both kernels matched the independent host sort, including unused slots and sentinel words. The integrated `OpenCLTest.SparsePoolOrder` case also passed on the non-display device.

## Risks and limits

The device measurements isolate selection. They exclude scoring, host submission and model execution. The host comparison of sparse reductions covered 224 partial results. It cannot establish device scheduling costs or full model parity.
