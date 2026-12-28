# Host argument reuse during Herald decode

## Evidence

Herald records 396 or 400 events and 534 or 540 events on successive devices in the long diagnostic run.
The run used a 17/23 layer split. Event timings do not measure host setter costs.
The original event file was unavailable. This reconstruction uses the counts from `QWEN4_MIXING.md` and the operations in `QWEN4_ROUTING.md`.

## Reproduction

Give each device its own bindings. Use two expansions per layer and one final expansion on the second device.
Use two residual operations per layer except at each device's final layer, where the replay uses one.

Keep scratch handles and dimensions stable. Change the weight handle for each expansion, normalisation and score projection.
Run the three expert operations once per layer. Exclude other projections and assume no intervening releases.

| Operation | Calls | Arguments per call | Original setters | Warm setters |
|---|---:|---:|---:|---:|
| Stream expansion | 81 | 8 | 648 | 81 |
| Residual injection and normalisation | 78 | 12 | 936 | 78 |
| Expert scores | 40 | 5 | 200 | 40 |
| Expert selection | 40 | 5 | 200 | 0 |
| Weighted combination | 40 | 8 | 320 | 0 |
| Total | 279 | | 2304 | 199 |

The first token needed 269 setters. A mock setter copied the argument bytes into indexed slots.

The replay checked each slot against its requested bytes after each cold and warm dispatch.
A separate timing loop alternated the order of the two implementations across 21 trials of 10000 tokens each.
With `g++ -std=c++23 -O3`, the median fell from 7.39 µs to 1.70 µs per simulated token.
This measures the host binding loop with a mock callback. It excludes the driver, buffer validation, queue submission and device execution.

## Correctness

OpenCL retains kernel arguments until another setter changes them.
Each selected kernel has one binding site per backend. The caller still validates each buffer and its extent.

Under `OCL-003-24`, a failed setter invalidates the list. Buffer release clears all lists before the driver can recycle a handle.
The bounded model checks two slots. The offline test checks kernel changes, signed zero, changed handles, failed setters and retries.
