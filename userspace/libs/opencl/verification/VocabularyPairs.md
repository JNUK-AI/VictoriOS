# Paired vocabulary projections on gfx1200

## Archived timings

The 5319-token request in the Herald event archive contains 31 decode steps after the first token.
The archive has the same digest as the [expert profile](ExpertScales.md).
Each second stage has 534 or 540 events after an 8192-byte read.
The next two groups contain the vocabulary projections with 1589248 and 2383872 global work items.

| Rows | Columns | Packed bytes | Median event time (ms) |
|---:|---:|---:|---:|
| 99328 | 2048 | 216137728 | 0.802 |
| 148992 | 2048 | 324206592 | 1.242 |

The two devices can work concurrently. Adding their event times would overstate the serial cost.
The separate historical wall measurement for the parallel projection and gather was 1.327 ms.
The archive predates the current kernels and cannot establish a throughput gain.

## Implementation

The host validates all three buffer extents before it selects the paired kernel under `OCL-003-23`.
The paired path accepts the two archived shapes and equal partitions of 124160 rows.
An equal partition contains 270172160 weight bytes and writes 496640 logit bytes.
Each of its 62080 groups owns two complete rows. The arithmetic and workgroup width remain unchanged.
The archive contains no timing for the equal partition.

The complete vocabulary and neighbouring shapes retain their previous dispatch.
Each group still uses 32 lanes to produce two adjacent logits.
Each lane keeps its original sequence of sixteen four-element dot products per vocabulary row.

Four lanes now share the scales for four iterations.
Each producer loads the half precision scales for both rows into one word.
Each consumer receives the same pair of scales as before, in iteration order.
Only lane zero uses the final sums. The kernel preserves the order of the additions there.

## Offline comparison

Compile the complete OpenCL C 1.2 profile with ROCm Clang for `amdgcn-amd-amdhsa` and `gfx1200`.
Use `-O3 -cl-mad-enable -cl-no-signed-zeros -S`.
The previous vocabulary path executes five global load instructions per iteration for sixteen iterations.
The paired path executes fourteen per iteration for four iterations.

| Per vocabulary row pair | Previous | Paired |
|---|---:|---:|
| Wave global load instructions in the loop | 80 | 56 |
| Scale values read per lane | 32 | 8 |
| Cross-lane `ds_bpermute` instructions for both reductions | 10 | 2 |
| Vector registers per lane | 28 | 60 |
| Compiler occupancy | 16 | 16 |
| Scratch bytes | 0 | 0 |

The existing output path uses 60 vector registers instead of 59. Its compiler occupancy remains 16.
Both compilations reported the same warning categories and counts.
Instruction counts do not measure memory traffic or elapsed time.

## Verification

`VocabularyPairInv` checks the final row pair, input positions and buffer bounds under `OCL-005-13`.
`OutputScaleInv` checks each four-lane permutation. `MixLaneZeroInv` checks the ordered reduction.
`PairedProjectionDispatch` checks neighbouring shapes and the missing kernel fallback.
`VocabularyProjectionLayout` checks every input position and both final row bounds.

A separate CPU replay used the original Q8_0 output weights and a deterministic input vector.
It compiled both OpenCL implementations for the host with address and undefined behaviour sanitisers.
It simulated wave exchanges and compared all 248320 logits bit for bit.
All logits matched. All 2048 results from one existing output projection also matched.
Invalid group sizes, excess groups and neighbouring dimensions returned before buffer access.

The replay cannot establish hardware parity or a decode rate.
Include both vocabulary partitions and the existing output projection in future device comparisons.
