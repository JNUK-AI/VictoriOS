# OpenCL decode on gfx1200

## Executive Summary

The backend reduces repeated host work and lane exchanges on the serial decode path. Ordered uploads protect caller data. Shape checks select specialised kernels for projections, recurrent state updates and expert routing.

## Architecture and behaviour

Argument reuse requires a successful binding on the same kernel during the same buffer lifetime. Single key pooling can write the raw ring slot in the same command. Staging storage remains protected until completion.

```mermaid
flowchart LR
    A[Validate buffers] --> B[Check dimensions]
    B --> C[Specialised kernel]
    B --> D[General kernel]
    C --> E[Ordered submission]
    D --> E
```

Expert and vocabulary projections share scale reads or unpack fields in register pairs. DeltaNet preparation retains the reduction order. The recurrent gate retains activations and the convolution reuses three history values.

## Mathematical analysis

A 128 element column splits into two ordered sums of 64 elements. Preserve the partial sum order before combining the halves. For the profiled vocabulary each equal partition covers the same number of rows.

$$
248320 / 2 = 124160
$$

## Quantitative findings

The specialised output paths cover the earlier uneven split and the equal split. The chart counts rows on the larger partition.

```mermaid
xychart-beta
    title "Largest vocabulary partition"
    x-axis ["Uneven", "Equal"]
    y-axis "Rows" 0 --> 150000
    bar [148992, 124160]
```

## Verification and limits

The library tests exercise dispatch boundaries, scale extraction, argument lifetimes and ring updates. The compute and OpenCL proofs cover ordering and buffer ownership. No device timing was collected. The caller must rebuild against the compute interface.
