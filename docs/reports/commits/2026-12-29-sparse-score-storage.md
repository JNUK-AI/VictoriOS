# Bound sparse attention scratch storage

## Executive Summary

The OpenCL backend checks the score matrix size before allocation. It releases its reference to obsolete scores before requesting more space. This reduces peak storage during long prompts.

## Architecture and behaviour

```mermaid
flowchart LR
    A[Checked score bytes] --> B{Fits current buffer}
    B -->|Yes| C[Reuse]
    B -->|No| D[Release reference] --> E[Allocate replacement]
```

## Mathematical analysis

For a batch of $B$ rows and a stride of $S$ scores, the buffer needs the following number of bytes.

$$
N = 4BS
$$

The backend checks the product before growth. A request just above 100663296 bytes can now use 134217728 bytes.

## Quantitative findings

```mermaid
xychart-beta
    x-axis ["Previous request", "Bounded request"]
    y-axis "Bytes" 0 --> 210000000
    bar [201326592, 134217728]
```

## Verification and limits

`OCL-003-28` and `OCL-003-29` cover growth and release order. The tests check overflow, reuse and allocation failure. Queued operations can retain storage. A display reserve can still prevent growth.
