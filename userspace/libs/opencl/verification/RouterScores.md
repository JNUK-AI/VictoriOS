# FP32 expert scores on gfx1200

## Selection

The archived Herald routing table reports 0.401 ms per token for scoring 256 experts across 40 layers.
This is the median of 31 step sums for the [long prompt](ExpertScales.md).
The separate selection and normalisation kernel took 0.334 ms per token.
The original events were unavailable for a fresh analysis.

Two earlier device trials favoured different loop schedules.
The current comparison uses compiler output. It cannot establish a time saving or a new decode rate.

## Computation

The host assigns 32 lanes to each row. Each lane reads four adjacent floats at a time.
The 256 by 2048 path groups four iterations to expose independent reads under `OCL-005-20`.
Each lane still adds sixteen dot products in order. The weights occupy 2097152 bytes per layer.

Only lane zero writes the score. The reduction uses one exchange across the two halves of the wave.
Four row shifts then preserve the lane-zero addition tree under `OCL-005-11`.
Other shapes in this kernel retain their original loops and use the same lane-zero reduction.
The separate split reduction for fewer than 64 rows remains unchanged.

## Offline comparison

The baseline digest of `RDNA4.cl` was `b4b9e39bc9f66a1b5efced975f66eddcd667aa4dd0cd99e86db2152ff01c43f2`.
ROCm Clang compiled the isolated variants for gfx1200 with OpenCL C 1.2 and `-O3 -cl-mad-enable -cl-no-signed-zeros`.
Count the `global_load_b128` instructions before the first load wait on the router path.
Multiply the load waits in one loop pass by the pass count for one row.

| Schedule | Loads before first wait | Load waits per wave | Vector registers | Code bytes |
|---|---:|---:|---:|---:|
| Original | 2 | 16 | 15 | 636 |
| Fixed width, factor 1 | 2 | 16 | 15 | 852 |
| Factor 2 | 4 | 16 | 22 | 960 |
| Factor 4 | 8 | 8 | 38 | 976 |
| Factor 8 | 16 | 10 | 70 | 1208 |
| Factor 16 | 21 | 11 | 91 | 1500 |

Factor four gives the fewest load waits in this comparison.
All schedules read the same 32 vectors of weights and inputs in each lane.
Each wait can take a different time. The additional registers also affect fallback shapes.

The complete profile reproduced the original and selected counts.
The reduction now uses one `ds_bpermute` and one associated wait, down from five each.
The compiler reported occupancy of 16 and zero scratch bytes for both builds.
Both builds produced the same warning counts and categories.

## Correctness checks

The temporal model and host test check vector order, lane ownership and final addresses.
A separate host harness emulated both kernels with 32 synchronised threads under address and undefined behaviour sanitisers.
It read the 40 trunk router matrices from the `UD-Q4_K_M` model.
A Mersenne Twister with seed 73 supplied a distinct synthetic FP32 input per layer.

All 10240 scores matched bit for bit. The eight highest scores selected the same experts in order for every layer.
An all-zero matrix checked ties with the smallest index first.
Fourteen adjacent shapes covered 255 to 257 rows and widths 2044, 2047, 2048, 2049 and 2052.
The harness checked output guards and one extra workgroup for each shape.
Device parity and throughput remain unmeasured.
