# Add small-block expert quantisation and tiered grouped prefill kernels

## Executive Summary

The model, compute, and OpenCL libraries now decode `Q2_0` and `IQ4_NL` expert tensors. The OpenCL backend also dispatches grouped matrix kernels across split device and host expert tables. These additions support mixed-precision sparse expert models without extra host copies.

## Architecture and behaviour

```mermaid
flowchart LR
    A["Build expert schedule"] --> B{"Lookup remap entry"}
    B -->|"Device index"| C["Read resident expert"]
    B -->|"Host index"| D["Read pinned expert"]
    C --> E["Accumulate tile output"]
    D --> E
```

## Mathematical analysis

Each `Q2_0` block stores 64 two-bit weights and one 16-bit scale in 18 bytes. The encoded byte size $B$ for $N$ elements is

$$
B = \frac{18 N}{64}
$$

## Quantitative findings

```mermaid
xychart-beta
    x-axis ["Zero-copy gate and up", "Zero-copy Q2_0 down", "Resident expert pass"]
    y-axis "Layer latency in ms" 0 --> 120
    bar [113.35, 4.79, 5.92]
```

## Verification and limits

`GGUF-003`, `COMP-002`, `OCL-002-20`, `OCL-005-27`, and `OCL-005-28` cover block decoding and tiered grouped dispatch. Unit tests verify numerical parity across reference and device paths. Sub-byte codebook reads across host links remain slower than resident device reads.
