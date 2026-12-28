# Register lookups for IQ4_XS experts on gfx1200

## Selection

The archived Herald expert projection table gives 0.314 ms per token for eight fused IQ4_XS gate and up calls.
This figure uses the median of 31 step sums for the [long prompt](ExpertScales.md).
The original events were unavailable for a new analysis.
The 3.354 ms total for all expert projections also includes other weight formats.

## Lookup and reduction

Each work item reads four packed bytes from each matrix per block.
The previous kernel read 16 signed table values from local memory per work item.
It also required a workgroup barrier after initialising the table.

Under `OCL-005-19`, two byte permutations select entries in the two halves of the same table.
A third permutation uses bit three of each index to select the correct half.
Each dot product retains the original signed values and byte order.
Only lane zero consumes the two sums. The ordered reduction from `OCL-005-11` preserves its addition tree.

## Offline compiler comparison

The baseline digest of `RDNA4.cl` was `438ced230373baa3f31d007cd8bfbdfd3b7358041ebc180bbba894c26a3213b5`.
ROCm Clang compiled the complete OpenCL C 1.2 profile for gfx1200 with `-O3 -cl-mad-enable -cl-no-signed-zeros`.
The first four rows count static instructions in the block loop. The other rows cover the complete kernel.

| Measure | Previous | Register lookup |
|---|---:|---:|
| Local table loads | 16 | 0 |
| Waits that include local memory | 8 | 0 |
| Byte permutations | 0 | 12 |
| Vector instructions including permutations | 71 | 95 |
| Wave exchanges using `ds_bpermute` | 10 | 2 |
| Local bytes per group | 64 | 0 |
| Vector registers | 39 | 37 |
| Compiler occupancy | 16 | 16 |
| Scratch bytes | 0 | 0 |

The compiler issued two fewer local memory warnings. Both builds retained two loop unrolling warnings.
The extra vector instructions can offset the removed loads and waits. Device parity and throughput remain unmeasured.

## Host checks

The temporal model checks every byte, position and nibble.
The host test uses distinct neighbouring bytes and compares both banks against the GGUF table.
An offline constant folding test compiled the new helper for gfx1200. All 2048 signed values matched.

A separate host harness emulated both kernel bodies with 32 synchronised threads under address and undefined behaviour sanitisers.
It used all eight IQ4_XS layer pairs from the `UD-Q4_K_M` model.
A Mersenne Twister with seed 73 supplied two input vectors per layer.
The selected expert indices were 0, 1, 17, 63, 127, 128, 254 and 255.
The second token used the reverse order.

The comparison sampled rows 0, 1, 7, 31, 127, 255, 510 and 511.
For the first token of layer zero it checked all 512 rows of experts 0 and 255.
All 2032 outputs matched bit for bit.
