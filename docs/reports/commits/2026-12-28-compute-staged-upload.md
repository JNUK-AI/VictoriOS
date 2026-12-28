# Staged uploads for compute backends

## Executive Summary

The compute interface lets a caller reuse its source bytes immediately after submission. Backends can retain a private copy for ordered execution. The default implementation completes the transfer before returning.

## Architecture and data lifetime

`COMP-001-18` requires the destination to observe the submitted bytes. A later edit of the source must leave that result intact.

```mermaid
flowchart LR
    A[Caller bytes] --> B[Backend copy] --> C[Ordered consumer]
    B --> D[Caller reuses source]
```

## Mathematical analysis

For a successful upload of $n$ bytes at offset zero, each destination byte must satisfy the following equality before the next consumer runs.

$$
D_i = S_i(t_{submit}), \quad 0 \le i < n
$$

```mermaid
sequenceDiagram
    Caller->>Backend: Submit bytes
    Backend->>Backend: Complete default upload
    Backend-->>Caller: Return upload result
    Caller->>Caller: Reuse source
```

## Quantitative findings

For the two decode transfers the source sizes differ by a factor of four. These are payload sizes in bytes for one direction.

```mermaid
xychart-beta
    title "Bytes per upload"
    x-axis ["Residual", "Hidden"]
    y-axis "Bytes" 0 --> 32768
    bar [32768, 8192]
```

## Verification and limits

`ComputeTest.StagedUpload` covers the synchronous fallback. The compute model checks reuse and ordering. A backend that defers writes must protect its private storage until completion. Rebuild consumers of the virtual interface.
