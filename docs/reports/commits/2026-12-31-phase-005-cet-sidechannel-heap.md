# Phase 005: Hardware Exploit Mitigations and Hardened Allocators

## Executive Summary

Phase 005 adds `CPUID`-gated hardware exploit mitigations, microarchitectural buffer clearing, core-domain `SMT` isolation, and hardened memory allocators. `Syscall.S` and `Interrupts.S` execute `VERW` on every Ring-0 to Ring-3 return when `MD_CLEAR` is present. `PageTable.hpp` masks non-present `L1TF` entries and encodes `CET` shadow-stack and `PKU` key bits. `CoreDomainSched.hpp` blocks untrusted parsers from sharing physical cores with secret holders. `KernelHeap.hpp`, `AllocatorHardening.hpp`, and `KaslrLayout.hpp` harden freelist metadata, quarantine freed chunks, and randomise kernel sections.

## Mitigation Architecture

The diagram shows how `CPUID` probing, scheduler isolation, page-table defences, and hardened allocators compose across Ring 0 and Ring 3.

```mermaid
flowchart LR
    Cpuid["KernelSmp.cpp (CPUID Leaf 7)"] --> Cet["CetPkuMitigations.hpp (CET / PKU / SPEC_CTRL)"]
    Cpuid --> Verw["Syscall.S & Interrupts.S (VERW Gate)"]
    Pte["PageTable.hpp (L1TF / SHSTK / PKU)"] --> Mmu["x86_64 MMU"]
    Domain["CoreDomainSched.hpp (SMT Isolation)"] --> Sched["Per-CPU Scheduler"]
    Kaslr["KaslrLayout.hpp (BLAKE3 Offsets)"] --> Heap["KernelHeap.hpp & AllocatorHardening.hpp"]
```

## Mathematical Formulation

`KaslrLayout.hpp` places each kernel section $s_i$ at a strictly increasing, page-aligned offset separated by a positive entropy-derived guard gap $g_i \in [1, 256]$ pages.

$$
o_0=4096\cdot g_0,\qquad o_i=o_{i-1}+\lceil s_{i-1}/4096\rceil\cdot 4096+4096\cdot g_i
$$

Freelist pointer masking applies an involution $p' = p \oplus m(k, a)$ so double masking restores the exact raw pointer address.

## Quantitative Footprint

The chart compares line counts for the four new Phase 005 headers. Every header stays well under the `800`-line Clean Code ceiling.

```mermaid
xychart-beta
    title "Phase 005 New Header Line Counts (max 800)"
    x-axis ["CetPku", "CoreDomainSched", "AllocatorHardening", "KaslrLayout"]
    y-axis "Lines" 0 --> 200
    bar [131, 99, 121, 104]
```

## Verification Summary

Three `Z3` proofs verify `PKRU` slot isolation, `L1TF` and shadow-stack `PTE` encodings, and `KASLR` non-overlap. One `TLA+` specification (`CoreDomainSched.tla`) confirms `SMT` domain safety across sibling transitions. Five new `ESBMC` harnesses and `page_table_bmc.cpp` pass with vacuity probes and zero new waivers. Host `GTest` suites and `QEMU` `-smp 4` boot checks confirm clean Ring-3 returns without `#GP` or `#UD` traps.
