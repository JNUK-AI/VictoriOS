# Engineering Report: NIC Shared-Memory Ring ESBMC Vacuity Probe Fix

- **Date:** `2027-01-02`
- **Scope:** `1` non-report file(s), `+18` / `-14` lines (`Delta = +4` LOC)

## 1. Executive Summary

This commit fixes a deterministic `Z3` `v4.13.3` vacuity-probe timeout in `verification/bmc/nic_shm_ring_bmc.cpp` inherited from upstream `e0bca62`.
Reusing one `NicShmRingBuffer` across symbolic out-of-range `ringPushFrame` and `ringPopFrame` calls created a read-after-symbolic-index-write on a datatype array, stalling `Z3` beyond `300 s`.
Isolating the out-of-range head, tail, and corrupt slot-length checks onto dedicated ring instances removes the array-extensionality bottleneck without weakening any assertion or solver flag.

## 2. Architectural and Behavioural Analysis

Normal verification of `nic_shm_ring_bmc.cpp` proved `UNSAT` in `0.8 s`.
Enabling `-DVICTORIOS_BMC_VACUITY_PROBE` forced `Z3` to build a `SAT` model across shared symbolic push and pop cursor states.
Because `NicShmRing.hpp` uses atomic loads and stores on slot fields, `ESBMC` encodes `ring.slots` as a `Z3` algebraic datatype array.
Separating `badPushRing`, `badPopRing`, and `badLenRing` verifies all three symbolic fail-closed invariants unconditionally on every run while keeping `NicShmRing.hpp` untouched.

```mermaid
flowchart LR
    Sym["Symbolic Out-Of-Range Inputs"]
    Push["badPushRing (head >= 4)"]
    Pop["badPopRing (tail >= 4)"]
    Len["badLenRing (slot.length > 16)"]
    Check["ESBMC + Z3 Vacuity Probe"]
    Sym --> Push
    Sym --> Pop
    Sym --> Len
    Push --> Check
    Pop --> Check
    Len --> Check
```

```mermaid
xychart-beta
    title "nic_shm_ring_bmc.cpp Vacuity Probe Wall Time (s)"
    x-axis ["Before (timeout)", "After (isolated)"]
    y-axis "Wall Time (s)" 0 --> 320
    bar [300, 14]
```

## 3. Quantitative Verification Model

Decoupling out-of-range push and pop instances removes the coupled `select(store(slots, h, v), t)` array term and cuts vacuity-probe wall time $T_{\text{vac}}$ by over `21x`:

$$T_{\text{vac}}^{\text{after}} = 14\text{ s} \ll T_{\text{vac}}^{\text{before}} > 300\text{ s}$$

## 4. Verification Summary

- **Normal `ESBMC` Proof:** Passed `54 / 54` properties (`0` failed) with `--overflow-check --unsigned-overflow-check` in `0.8 s`.
- **Vacuity Probe Check:** Triggered `VANGUARD_VACUITY_PROBE` cleanly in `14 s` (`1 / 55` expected probe violation).
- **Formatting and Style:** Formatted with `clang-format` (WebKit style) and verified under `ASD-STE100`.
