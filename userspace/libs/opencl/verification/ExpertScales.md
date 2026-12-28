# Expert projection checks on gfx1200

## Selection from the archived profile

The Qwen4 diagnostic trace used 17 layers on the first device and 23 on the second.
Its Secure Hash Algorithm (SHA-256) digest is `ae7cf1a00f95b700fd3c638b9cbb9eef4fd09dee04ae103f648a1d01c02a9abb`.
The archive predates the current kernels.

For the 5319-token prompt, pair consecutive groups of 396 and 534 events or 400 and 540 events.
These follow reads of 32768 and 8192 bytes respectively.
Sum matching event durations across both stages for each step. Take the median over 31 steps.

| Kernel suffix | Calls per step | Median per step (ms) |
|---|---:|---:|
| `moe_fused_swiglu_q4_k` | 24 | 1.073 |
| `moe_fused_swiglu_q5_k` | 8 | 0.496 |
| `moe_matvec_q5_k_smallk` | 32 | 1.189 |
| Combined | 64 | 2.769 |

The combined median uses the per-step sums. The individual medians need not add.
These times include weight loads and arithmetic. The trace does not isolate scale extraction.

## Packed fields and reduction order

Each super-block contains twelve bytes of scale and minimum data.
The first two chunks use the lower six bits of the first eight bytes.
The last two combine four-bit fields from the final word with the upper two bits of the corresponding earlier bytes.
The helper packs two scales and two minima into one word before converting each byte to a float.

The two fused kernels only consume the final sums in lane zero.
They retain the original addition order there. The down projection keeps its half-wave reduction.

## Offline comparison

The baseline is VictoriOS `935db0a`.
Compile the complete profile with ROCm Clang for `amdgcn-amd-amdhsa` and `gfx1200`.
Use `-O3 -cl-std=CL1.2 -cl-mad-enable -cl-no-signed-zeros -S`.
Count assembly lines starting with `v_` in each entry, including each loop body and tail once.

| Projection | Vector instructions | Vector registers | Compiler occupancy |
|---|---:|---:|---:|
| Q4_K gate and up | 1210 → 970 | 153 → 111 | 9 → 12 |
| Q5_K gate and up | 738 → 578 | 99 → 100 | 12 → 12 |
| Q5_K down | 460 → 406 | 49 → 50 | 16 → 16 |

Neither build allocated scratch memory for these entries. Both builds reported the same warning categories and counts.
The two fused kernels each reduced the number of `ds_bpermute` instructions from ten to two.

## Correctness and limits

`ExpertScaleInv` checks the source of each output bit under `OCL-005-17`.
`ExpertScalePairs` compares single-bit changes against both GGUF decoders with zero and unit weights.
`ExpertScaleConsumers` checks the three embedded kernel paths.
`MixLaneZeroInv` checks the ordered reduction tree under `OCL-005-11`.

A separate sanitised CPU check compiled the helper for the host and supplied the OpenCL bit selection operation.
It matched 134217728 scale and minimum pairs against scalar extraction across all three-byte combinations for each position.
A host simulation of wave exchanges matched 5088 output values bit for bit across 84 cases.
These checks cannot establish device execution time or device parity.
Measure throughput and compare outputs on hardware before attributing a decode speed increase to this change.
