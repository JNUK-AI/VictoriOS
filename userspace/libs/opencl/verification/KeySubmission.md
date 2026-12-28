# Single-key command submission

The archived Herald sparse attention profile covers 310 pool selections in 31 long decode steps.
The forward pass appends one raw key in each of ten attention layers per step.
The model completes one pool every four positions. These counts describe that path with separate buffers.

## Four consecutive decode positions

| Command | Earlier | Revised |
|---|---:|---:|
| Pool launches | 10 | 10 |
| Ring update launches | 40 | 0 |
| In-order buffer copies | 0 | 30 |
| Total queue commands | 50 | 40 |
| Argument setters | 360 | 130 |

Each original ring launch used six setters. Each pool now takes thirteen arguments instead of twelve.
A copy replaces one kernel on each incomplete pool. A closing pool writes the raw row within the existing workgroup.

These counts exclude every other decode operation. The archive gives no isolated host submission cost.
A driver can implement a copy with a device kernel. Measure the complete pipeline before assigning a time saving.

## Limits

The dispatcher validates all buffer extents before either command under `OCL-003-25`.
The 16-slot ring holds at most seven older keys needed by this pool.
The new position cannot overlap those keys under `OCL-002-18`.

Each lane stores its own raw components. The pooling loop reads the closing key from the projection buffer.
The pool calculation keeps the same addition order and conversion.
Batches and shared ring handles retain the separate update kernel.

## Offline comparison

A CPU simulation ran both kernel bodies with 64 workers and a barrier at each local memory fence.
It used 48 positions per case, compression ratios 1, 2, 4 and 8, and widths 2, 62, 64, 66, 128, 192 and 256.
The comparison matched all 1344 ring states and 630 completed pools byte for byte.

This comparison uses host arithmetic. It does not establish driver behaviour or device timing.
