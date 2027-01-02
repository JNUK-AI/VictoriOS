# Engineering Report: Service Manager ESBMC Proof Hardening And Harness Split

- **Date:** `2027-01-02`
- **Scope:** `10` non-report file(s), `+563` / `-243` lines (`Delta = +320` LOC)

## 1. Executive Summary

This commit hardens the `ESBMC` bounded model checking proofs for the `VictoriOS` userspace service manager and `BLAKE3` hashing path.
It replaces implicit aggregate assignments and raw pointer-decay scans with explicit slot-indexed writes and statically bounded loops across five freestanding headers.
The monolithic service manager `BMC` harness splits into four focused `ESBMC` targets wired cleanly in `models/sysml/verification/service_manager_verify.sysml`.
Every split harness verifies all memory, alignment, overflow, and functional assertions well within the `300 s` `Vanguard` budget without weakening any solver checks.

## 2. Architectural and Behavioural Analysis

Four distinct symbolic execution bottlenecks previously caused `verification/bmc/service_manager_bmc.cpp` to exceed the `300 s` `ESBMC` timeout under `--clang-cpp-irep2-adjust-only`.
First, implicit aggregate assignment on `AppManifest` and `ServiceGenerationSnapshot` triggered `ESBMC` misaligned-field lowering faults, which explicit field-by-field reset and copy helpers eliminate.
Second, `const char*` decay in `ServiceGraph` string scans prevented constant folding on `m_manifests`, causing `validateAndResolve` to unwind all `32` service slots.
Third, `ServiceSupervisor::hashManifestFields` previously hashed `206` padded bytes per service, while `Blake3Hasher::clear` wiped all `1728` untouched Merkle stack bytes twice on destruction.
Length-prefixed manifest hashing, `maxStackLen_` high-water tracking, and `dirty_` destructor gating preserve complete zeroisation of all written secret state while reducing redundant volatile wipes by `29x`.

```mermaid
flowchart LR
    Graph["ServiceGraph (cstrEqArr + Slot Copy)"]
    Sup["ServiceSupervisor (Length-Prefixed BLAKE3)"]
    Blake["Blake3Hasher (maxStackLen_ + dirty_)"]
    H1["service_manager_bmc.cpp (1016 props)"]
    H2["service_manifest_bmc.cpp (263 props)"]
    H3["service_log_ring_bmc.cpp (49 props)"]
    H4["service_proc_fmt_bmc.cpp (382 props)"]
    Graph --> H1
    Sup --> H1
    Blake --> Sup
    Blake --> H4
    H2 --> Graph
    H3 --> H4
```

```mermaid
sequenceDiagram
    autonumber
    participant Harness as Split BMC Harness
    participant ESBMC as ESBMC 8.9.0 + Z3 4.13.3
    participant SysML as service_manager_verify.sysml
    Harness->>ESBMC: Symbolic execution with overflow and alignment checks
    ESBMC-->>Harness: All 1710 service properties verified cleanly
    Harness->>ESBMC: Re-run with VICTORIOS_BMC_VACUITY_PROBE
    ESBMC-->>Harness: Confirm VANGUARD_VACUITY_PROBE fails as expected
    SysML-->>ESBMC: Trace all 128 BMC harnesses with zero orphans
```

## 3. Quantitative Verification and Complexity Model

Bounding `Blake3Hasher::clear` to the written Merkle stack high-water mark $d_{\max} \in [0, 54]$ reduces volatile wipe stores $W$ to one active sweep:

$$W(d_{\max}) = 128 + 32 \cdot d_{\max} \le 1856 \text{ bytes} \quad \text{vs.} \quad W_{\text{prior}} = 3712 \text{ bytes}$$

For single-chunk digests ($d_{\max} = 0$), zeroisation drops from `3712` byte stores to `128` byte stores while wiping `cv_`, `keyWords_`, and `block_`.

| Verification Harness | Scope Covered | Properties Passed | Container Wall Time |
| :--- | :--- | :---: | :---: |
| `service_manager_bmc.cpp` | `ServiceGraph` and `ServiceSupervisor` | `1016 / 1016` | `102 s` |
| `service_proc_fmt_bmc.cpp` | `SvcProtocol` and `ServiceProcFmt` | `382 / 382` | `28 s` |
| `service_manifest_bmc.cpp` | `ServiceManifestParser` and `ServiceGenerationLoader` | `263 / 263` | `106 s` |
| `service_log_ring_bmc.cpp` | `ServiceLogRing` wrap-around and zeroisation | `49 / 49` | `106 s` |
| `crypto_symmetric_bmc.cpp` | `Blake3Hasher` and symmetric primitives | `763 / 763` | `48 s` |

```mermaid
xychart-beta
    title "ESBMC Verified Properties Per Harness"
    x-axis ["svc_mgr", "svc_fmt", "svc_man", "svc_log", "crypto"]
    y-axis "Verified Properties" 0 --> 1100
    bar [1016, 382, 263, 49, 763]
```

## 4. Verification Summary

- **Host `GTest` Suite:** Rebuilt `victorios_host_tests` and passed all `31 / 31` service manager and cryptographic test cases in `629 ms`.
- **Formal Traceability and Proof Hygiene:** Passed `Vanguard` `@NormativeRef` (`1786 / 1786` cited) and proof hygiene (`72` `SMT`, `128` `BMC`, `43` `TLA+`) cleanly.
- **Formatting and Line Ceilings:** Formatted all modified C++23 files with `clang-format` (WebKit style) and confirmed every header stays within `<= 800` lines (`451` to `799` lines).
