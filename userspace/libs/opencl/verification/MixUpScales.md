# Four-stream hyper-connection up projection on gfx1200

## Profile and scope

The archived Qwen4 profile measured 81 up projections and stream combinations per generated token.
The median sum across both pipeline stages was 1.021 ms per token over 31 long-prompt steps.
The trace used the 5319-token prompt and the [expert profile](ExpertScales.md) event groups.
The analysis uses the archived Herald mixing table. The raw events were unavailable for this change.

A separate Release run measured 46.36 tokens/s. Reaching 60 tokens/s from that rate requires about 4.90 ms less per token.
The timings come from different runs. The projection time includes work that scale sharing retains.

## Scale ownership

Each wave combines four streams at one hidden coordinate.
Each stream uses eight blocks of 32 weights. Eight adjacent lanes consume one block in each half of the row.
Under `OCL-005-18`, lane j in each quartet loads both scales for stream j.

Four broadcasts then supply the same ordered scale pairs to every consumer.
Each consumer retains its original signed bytes, dot products and fused additions.
Only the four-stream path with 256 inputs changes. The workgroup, buffer sizes and fallback stay unchanged.

## Offline comparison

The baseline includes the previous expert and vocabulary changes.
The digest of `RDNA4.cl` was `1cc663272f1b329cb7163403772a81dbd0b2167cebc9538c391377390ce21d05`.
ROCm Clang compiled the complete profile for gfx1200 with OpenCL C 1.2 and `-O3 -cl-mad-enable -cl-no-signed-zeros`.
The first five rows count static instructions in the specialised branch, excluding the common injection update and fallback.

| Measure | Previous | Shared scales |
|---|---:|---:|
| Half scale loads | 8 | 2 |
| Global loads including scales | 22 | 16 |
| Load waits | 16 | 10 |
| Quartet broadcasts | 0 | 4 |
| Vector instructions | 393 | 395 |
| Vector registers per kernel | 91 | 72 |
| Compiler occupancy | 16 | 16 |
| Scratch bytes | 0 | 0 |
| Kernel code bytes | 5032 | 4956 |

Both builds produced the same warning counts and categories.
The packed matrix still occupies 2228224 bytes. The new scale loads span four streams.
Device measurements must establish the cost of these accesses and broadcasts. Instruction counts alone cannot predict throughput.

## Correctness evidence

The temporal invariant and host test check every scale owner and the last row bounds.
A separate host harness emulated 32 lanes with barriers under address and undefined behaviour sanitisers.
It used the original and revised kernel bodies with host equivalents for vector constructors, loads and wave operations.

The harness used the two `UD-Q4_K_M` model shards and synthetic inputs from a Mersenne Twister with seed 73.
It compared all 2048 output coordinates of the final projection.
It sampled coordinates 0, 1, 511, 1023, 2046 and 2047 in each of the 80 layer projections.
One layer projection also used a second token.
All 2534 results and the updated injection buffers matched bit for bit.

Extra two-token checks used 17 hidden coordinates, stream counts 1, 3 and 4, and widths 32, 128, 256 and 288.
All 408 results matched. Device parity and throughput remain unmeasured.
